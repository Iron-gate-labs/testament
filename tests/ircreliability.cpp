// Sprint 12B: loopback regression fixtures for IRC connection reliability. Each case reproduces a
// registration or transport behaviour seen on public networks (ident delays, nickname collisions,
// servers without CAP, ERROR closes, dead connections, broken address families) without any
// external network access.
#include "ircclient.h"
#include "endpointdirectory.h"
#include "fellowshipworkspace.h"
#include <QApplication>
#include <QComboBox>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QToolButton>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QNetworkProxy>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTextStream>
#include <QThread>

namespace {
template <typename Condition> bool until(Condition condition, int ms = 4000) {
    QElapsedTimer timer; timer.start();
    do {
        QCoreApplication::processEvents();
        if (condition()) return true;
        QThread::msleep(1);
    } while (timer.elapsed() < ms);
    return false;
}

class TlsServer : public QTcpServer {
public:
    QSslCertificate cert; QSslKey key;
    QSslSocket *peer = nullptr;
    QByteArray received;
    void incomingConnection(qintptr descriptor) override {
        auto *socket = new QSslSocket(this);
        if (!socket->setSocketDescriptor(descriptor)) { delete socket; return; }
        socket->setLocalCertificate(cert); socket->setPrivateKey(key);
        connect(socket, &QSslSocket::readyRead, this, [this, socket] { received += socket->readAll(); });
        peer = socket;
        socket->startServerEncryption();
    }
};

struct Plain {
    QTcpServer server;
    QTcpSocket *peer = nullptr;
    QByteArray received;
    explicit Plain(const QHostAddress &address = QHostAddress::LocalHost) {
        server.setProxy(QNetworkProxy::NoProxy);
        server.listen(address, 0);
    }
    bool accept() {
        if (!until([&] { return server.hasPendingConnections(); })) return false;
        peer = server.nextPendingConnection();
        received.clear();
        return peer != nullptr;
    }
    bool saw(const QByteArray &part, int ms = 4000) {
        return until([&] { if (peer) received += peer->readAll(); return received.contains(part); }, ms);
    }
    void send(const QByteArray &bytes) { peer->write(bytes); peer->flush(); }
};

IrcConnectOptions plain(int port, const QString &nick = "Reader") {
    IrcConnectOptions options;
    options.host = "127.0.0.1"; options.port = port; options.tls = false;
    options.nickname = nick; options.username = "reader"; options.realName = "Test Reader";
    return options;
}
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QTemporaryDir profile;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, profile.path());
    app.setOrganizationName("Testament test");
    app.setApplicationName("IRC reliability");
    QTextStream out(stdout);
    int failures = 0;
    auto check = [&](bool ok, const QString &label) { out << (ok ? "PASS " : "FAIL ") << label << Qt::endl; failures += !ok; };

    // --- identity validation and defaults -------------------------------------------------------
    {
        IrcClient client;
        auto options = plain(1, "9lives");
        check(!client.start(options) && client.lastError().contains("must start with") && !client.active(),
              "invalid nickname is explained before any connection");
        check(IrcClient::safeUsername("Ünïcode.User", "x") == "ncodeuser" &&
              IrcClient::safeUsername({}, "Reader[1]") == "reader1" && IrcClient::safeUsername("..", "[]") == "testament",
              "USER name is reduced to portable ASCII");
        options = plain(1);
        options.serverPassword = "secret";
        check(!client.start(options) && client.lastError().contains("verified TLS"), "server password refused without TLS");
        options = plain(1);
        options.auth = IrcConnectOptions::Auth::NickServ; options.password = "secret";
        check(!client.start(options) && client.lastError().contains("verified TLS"), "NickServ password refused without TLS");
        check(IrcClient::Timing{}.registrationMs >= 60000 && IrcClient::Timing{}.connectMs >= 10000,
              "registration allows for slow ident and reverse-DNS checks (was 20 s for everything)");
    }

    // --- empty real name, ignored CAP, ircu-style PING cookie before welcome ------------------------
    {
        Plain fixture;
        IrcClient client;
        auto options = plain(fixture.server.serverPort());
        options.realName.clear();
        check(client.start(options) && fixture.accept(), "connects for registration fixture");
        check(fixture.saw("USER reader 0 * :Reader\r\n"), "empty real name falls back to the nickname (servers reject an empty one)");
        fixture.send("PING :1234567\r\n");
        check(fixture.saw("PONG :1234567\r\n") && !client.ready(), "PING during registration is answered");
        fixture.send(":srv 001 Reader :Welcome\r\n");
        check(until([&] { return client.ready(); }) && !fixture.received.contains("CAP END"),
              "server without CAP support registers and receives no stray CAP END");
        fixture.send(":alice!a@h PRIVMSG Reader :caf\xe9 latin\r\n");
        QString body;
        QObject::connect(&client, &IrcClient::message, &app, [&](const QString &, const QString &, const QString &text, bool) { body = text; });
        check(until([&] { return body == QString::fromUtf8("café latin"); }), "non-UTF-8 text falls back to Latin-1");
        client.stop();
        check(fixture.saw("QUIT :Leaving Testament") && until([&] { return !client.active(); }) && !client.reconnectable(),
              "user disconnect is final and never auto-reconnects");
    }

    // --- 421 for CAP ------------------------------------------------------------------------------
    {
        Plain fixture;
        IrcClient client;
        check(client.start(plain(fixture.server.serverPort())) && fixture.accept() && fixture.saw("USER "), "CAP-less fixture");
        fixture.send(":srv 421 * CAP :Unknown command\r\n:srv 001 Reader :Welcome\r\n");
        check(until([&] { return client.ready(); }), "421 for CAP continues ordinary registration");
        client.stop();
    }

    // --- nickname collisions ------------------------------------------------------------------------
    {
        Plain fixture;
        IrcClient client;
        auto options = plain(fixture.server.serverPort());
        options.alternateNicknames = QStringList{"ReaderAlt"};
        check(client.start(options) && fixture.accept() && fixture.saw("USER "), "collision fixture");
        fixture.send(":srv CAP * LS :multi-prefix\r\n");
        check(fixture.saw("CAP REQ :multi-prefix\r\n"), "CAP REQ sent");
        fixture.send(":srv CAP * ACK :multi-prefix\r\n");
        check(fixture.saw("CAP END\r\n"), "CAP END after ACK");
        fixture.send(":srv 433 * Reader :Nickname is already in use\r\n");
        check(fixture.saw("NICK ReaderAlt\r\n"), "433 during registration tries the configured alternate");
        fixture.send(":srv 433 * ReaderAlt :Nickname is already in use\r\n");
        check(fixture.saw("NICK Reader_\r\n"), "then a generated alternate");
        fixture.send(":srv 001 Reader_ :Welcome\r\n");
        check(until([&] { return client.ready(); }) && client.nickname() == "Reader_", "registration completes under the alternate nickname");
        client.stop();
    }
    {
        Plain fixture;
        IrcClient client;
        QString status;
        QObject::connect(&client, &IrcClient::status, &app, [&](const QString &text, bool) { status = text; });
        check(client.start(plain(fixture.server.serverPort())) && fixture.accept() && fixture.saw("USER "), "exhaustion fixture");
        for (int i = 0; i < 6 && client.active(); ++i) {
            fixture.send(":srv 433 * x :Nickname is already in use\r\n");
            until([&] { return !client.active(); }, 150);
        }
        check(until([&] { return !client.active(); }) && status.contains("unavailable") && !client.reconnectable(),
              "exhausted nicknames end with a clear, non-retrying message");
    }
    {
        Plain fixture;
        IrcClient client;
        QString status;
        QObject::connect(&client, &IrcClient::status, &app, [&](const QString &text, bool) { status = text; });
        check(client.start(plain(fixture.server.serverPort())) && fixture.accept() && fixture.saw("USER "), "erroneous nick fixture");
        fixture.send(":srv 432 * Reader :Erroneous Nickname\r\n");
        check(until([&] { return !client.active(); }) && status.contains("rejected the nickname") && status.contains("Erroneous"),
              "432 reports the server's reason instead of timing out");
    }

    // --- ERROR closes, bans, passwords --------------------------------------------------------------
    for (const bool ban : {false, true}) {
        Plain fixture;
        IrcClient client;
        QString status;
        QObject::connect(&client, &IrcClient::status, &app, [&](const QString &text, bool) { status = text; });
        check(client.start(plain(fixture.server.serverPort())) && fixture.accept() && fixture.saw("USER "), "ERROR fixture");
        fixture.send(ban ? "ERROR :Closing Link: Reader[127.0.0.1] (K-Lined)\r\n"
                         : "ERROR :Closing Link: 127.0.0.1 (Throttled: Reconnecting too fast)\r\n");
        fixture.peer->disconnectFromHost();
        check(until([&] { return !client.active(); }) && status.contains(ban ? "K-Lined" : "Throttled") &&
              client.reconnectable() == !ban,
              ban ? "ERROR ban reason is shown and blocks automatic retry" : "ERROR reason is shown on disconnect and retry stays possible");
    }
    {
        Plain fixture;
        IrcClient client;
        QString status;
        QObject::connect(&client, &IrcClient::status, &app, [&](const QString &text, bool) { status = text; });
        check(client.start(plain(fixture.server.serverPort())) && fixture.accept() && fixture.saw("USER "), "464 fixture");
        fixture.send(":srv 464 Reader :Password incorrect\r\n");
        check(until([&] { return !client.active(); }) && status.contains("password was rejected"), "464 is reported");
    }

    // --- timeouts, keepalive and cancellation -------------------------------------------------------
    {
        Plain fixture;
        IrcClient client;
        IrcClient::Timing fast; fast.registrationMs = 400;
        client.setTiming(fast);
        QString status;
        QObject::connect(&client, &IrcClient::status, &app, [&](const QString &text, bool) { status = text; });
        check(client.start(plain(fixture.server.serverPort())) && fixture.accept(), "silent server fixture");
        check(until([&] { return !client.active(); }) && status.contains("registration timed out") && client.reconnectable(),
              "registration timeout is reported and retryable");
    }
    {
        Plain fixture;
        IrcClient client;
        IrcClient::Timing fast; fast.idlePingMs = 200; fast.pingTimeoutMs = 300;
        client.setTiming(fast);
        QString status;
        QObject::connect(&client, &IrcClient::status, &app, [&](const QString &text, bool) { status = text; });
        check(client.start(plain(fixture.server.serverPort())) && fixture.accept() && fixture.saw("USER "), "keepalive fixture");
        fixture.send(":srv 001 Reader :Welcome\r\n");
        check(until([&] { return client.ready(); }) && fixture.saw("PING :testament\r\n", 2000),
              "idle established session sends a client PING");
        check(until([&] { return !client.active(); }, 3000) && status.contains("ping timeout") && client.reconnectable(),
              "unanswered PING ends a dead session as retryable");
    }
    {
        Plain fixture;
        IrcClient client;
        QString status;
        QObject::connect(&client, &IrcClient::status, &app, [&](const QString &text, bool) { status = text; });
        check(client.start(plain(fixture.server.serverPort())) && fixture.accept() && fixture.saw("USER "), "cancel fixture");
        client.stop();
        check(!client.active() && status == "Connection cancelled." && !client.reconnectable() &&
              client.state() == IrcClient::State::Offline, "registration can be cancelled manually");
    }

    // --- alternate servers and address families -----------------------------------------------------
    {
        QTcpServer closed; closed.listen(QHostAddress::LocalHost, 0);
        const int refusedPort = closed.serverPort();
        closed.close();
        Plain fixture;
        IrcClient client;
        auto options = plain(refusedPort);
        options.alternateServers = {{"127.0.0.1", fixture.server.serverPort()}};
        check(client.start(options) && fixture.accept() && fixture.saw("USER "), "refused primary fails over to the alternate server");
        fixture.send(":srv 001 Reader :Welcome\r\n");
        check(until([&] { return client.ready(); }) && client.connectedServer() == "127.0.0.1" &&
              client.diagnostics().join('\n').contains("Trying alternate server"), "alternate server registration");
        client.stop();
    }
    {
        Plain fixture(QHostAddress::LocalHost);   // IPv4 only: any IPv6 attempt for "localhost" is refused
        IrcClient client;
        auto options = plain(fixture.server.serverPort());
        options.host = "localhost";
        check(client.start(options) && fixture.accept() && fixture.saw("USER "),
              "hostname resolution falls back across address families");
        check(client.diagnostics().join('\n').contains("Resolved localhost"), "resolution is recorded in the connection log");
        client.stop();
    }
    {
        IrcClient client;
        IrcClient::Timing fast; fast.resolveMs = 3000;
        client.setTiming(fast);
        QString status;
        QObject::connect(&client, &IrcClient::status, &app, [&](const QString &text, bool) { status = text; });
        auto options = plain(6667);
        options.host = "unresolvable.testament.invalid";
        check(client.start(options) && until([&] { return !client.active(); }, 6000) &&
              status.startsWith("Unable to connect:") && client.reconnectable(), "DNS failure is explained");
    }

    // --- TLS: hostname verification, server password ordering, NickServ, redaction -------------------
    if (!QSslSocket::supportsSsl()) {
        out << "FAIL TLS backend unavailable" << Qt::endl;
        return 1;
    }
    QFile trustedCert(app.arguments().value(1)), trustedKey(app.arguments().value(2));
    QFile mismatchCert(app.arguments().value(3)), mismatchKey(app.arguments().value(4));
    if (!trustedCert.open(QIODevice::ReadOnly) || !trustedKey.open(QIODevice::ReadOnly) ||
        !mismatchCert.open(QIODevice::ReadOnly) || !mismatchKey.open(QIODevice::ReadOnly)) return 1;
    const QSslCertificate trusted(trustedCert.readAll()), mismatch(mismatchCert.readAll());
    const QSslKey trustedPrivate(trustedKey.readAll(), QSsl::Rsa), mismatchPrivate(mismatchKey.readAll(), QSsl::Rsa);
    const auto original = QSslConfiguration::defaultConfiguration();
    auto configuration = original;
    configuration.addCaCertificate(trusted);
    configuration.addCaCertificate(mismatch);
    QSslConfiguration::setDefaultConfiguration(configuration);
    {
        TlsServer server; server.setProxy(QNetworkProxy::NoProxy);
        server.cert = mismatch; server.key = mismatchPrivate;
        server.listen(QHostAddress::LocalHost, 0);
        IrcClient client;
        QString status;
        QObject::connect(&client, &IrcClient::status, &app, [&](const QString &text, bool) { status = text; });
        auto options = plain(server.serverPort()); options.tls = true;
        check(client.start(options) && until([&] { return !client.active(); }) && status.contains("TLS verification failed") &&
              status.toLower().contains("host") && server.received.isEmpty() && !client.reconnectable(),
              "a trusted certificate for another hostname is refused and nothing is sent");
    }
    for (const QString host : {QStringLiteral("127.0.0.1"), QStringLiteral("localhost")}) {
        TlsServer server; server.setProxy(QNetworkProxy::NoProxy);
        server.cert = trusted; server.key = trustedPrivate;
        server.listen(QHostAddress::LocalHost, 0);
        IrcClient client;
        auto options = plain(server.serverPort()); options.tls = true; options.host = host;
        options.serverPassword = "bouncer-secret";
        options.auth = IrcConnectOptions::Auth::NickServ;
        options.account = "reader"; options.password = "nickserv-secret";
        check(client.start(options) && until([&] { return server.received.contains("USER "); }),
              "verified TLS registration via " + host);
        const auto wire = server.received;
        const int cap = wire.indexOf("CAP LS 302"), pass = wire.indexOf("PASS bouncer-secret"),
                  nickAt = wire.indexOf("NICK Reader"), userAt = wire.indexOf("USER reader");
        check(cap >= 0 && cap < pass && pass < nickAt && nickAt < userAt, "CAP LS, PASS, NICK, USER are sent in order");
        server.peer->write(":srv CAP * LS :sasl\r\n");
        until([&] { return server.received.contains("CAP END"); });
        server.peer->write(":srv 001 Reader :Welcome\r\n");
        check(until([&] { return client.ready() && server.received.contains("PRIVMSG NickServ :IDENTIFY reader nickserv-secret\r\n"); }),
              "NickServ identification is sent once registration completes, without requiring SASL");
        const auto report = client.diagnosticReport();
        check(!report.contains("bouncer-secret") && !report.contains("nickserv-secret") && report.contains("PASS [redacted]") &&
              report.contains("[service authentication redacted]") && report.contains("TLS established"),
              "connection log redacts the server password and service authentication");
        client.stop();
    }
    {
        TlsServer server; server.setProxy(QNetworkProxy::NoProxy);
        server.cert = trusted; server.key = trustedPrivate;
        server.listen(QHostAddress::LocalHost, 0);
        IrcClient client;
        auto options = plain(server.serverPort()); options.tls = true;
        options.auth = IrcConnectOptions::Auth::SaslPlain; options.account = "reader"; options.password = "sasl-secret";
        check(client.start(options) && until([&] { return server.received.contains("USER "); }), "SASL redaction fixture");
        server.peer->write(":srv CAP * LS :sasl=PLAIN\r\n");
        until([&] { return server.received.contains("CAP REQ :sasl"); });
        server.peer->write(":srv CAP * ACK :sasl\r\nAUTHENTICATE +\r\n");
        const auto encoded = QByteArray("\0reader\0sasl-secret", 19).toBase64();
        check(until([&] { return server.received.contains("AUTHENTICATE " + encoded); }), "SASL payload sent");
        server.peer->write(":srv 903 Reader :SASL authentication successful\r\n:srv 001 Reader :Welcome\r\n");
        check(until([&] { return client.ready(); }), "SASL registration");
        const auto report = client.diagnosticReport();
        check(!report.contains(QString::fromLatin1(encoded)) && report.contains("AUTHENTICATE [redacted]") &&
              report.contains("AUTHENTICATE PLAIN"), "connection log never contains the SASL payload");
        client.submit("#room", "private words");
        check(!client.diagnosticReport().contains("private words") && client.diagnosticReport().contains("[message, 13 bytes]"),
              "connection log omits message text");
        client.stop();
    }
    QSslConfiguration::setDefaultConfiguration(original);

    // --- Fellowship workspace wiring -----------------------------------------------------------------
    {
        ScriptureEngine scripture;
        FellowshipWorkspace fellowship(scripture, nullptr);
        QStringList actions;
        for (auto *menu : fellowship.findChildren<QMenu *>()) for (auto *action : menu->actions()) actions << action->text();
        check(actions.contains("Connection log…") && actions.contains("Copy connection log") &&
              actions.contains("Connect with account or password…") && !actions.contains("Connect with SASL…"),
              "Fellowship offers the redacted connection log and one authentication dialog");
        QPushButton *disconnectButton = nullptr;
        for (auto *button : fellowship.findChildren<QPushButton *>()) if (button->text() == "Disconnect") disconnectButton = button;
        check(disconnectButton && !disconnectButton->isEnabled(), "Disconnect/Cancel is idle until a connection starts");
        auto *directory = static_cast<EndpointDirectory *>(fellowship.findChild<QWidget *>("ircEndpointDirectory"));
        QComboBox *channels = nullptr;
        for (auto *box : fellowship.findChildren<QComboBox *>()) if (box->accessibleName() == "Suggested IRC channels") channels = box;
        if (!directory || !channels) return 1;
        auto *networks = directory->selector();
        networks->setCurrentIndex(networks->findData("chalice-0"));
        check(directory->selected().host == "irc.christian-chat-chalice.com" && directory->selected().tls &&
              channels->findText("#christian-chat-chalice") >= 0 && channels->currentIndex() < 0,
              "Christian Chat Chalice offers its channel without joining");
        networks->setCurrentIndex(networks->findData("irc-libera-chat"));
        check(directory->selected().alternates.contains("irc.ipv4.libera.chat:6697"), "directory alternates reach the connection");
        networks->setCurrentIndex(networks->findData("irc-undernet"));
        check(!directory->selected().tls && networks->currentText().contains("unencrypted"),
              "networks without a documented TLS port are marked unencrypted rather than failing a TLS handshake");
        networks->setCurrentIndex(networks->findData("irc-rizon"));
        check(directory->selected().host.isEmpty(), "unverified leads are listed but not connectable");
        check(!fellowship.findChild<IrcClient *>()->active(), "selecting networks never connects");
    }

    // --- redaction rules ----------------------------------------------------------------------------
    check(IrcClient::redact("PRIVMSG Q@CServe.quakenet.org :AUTH user pass", true).endsWith("[service authentication redacted]") &&
          IrcClient::redact("PRIVMSG x@channels.undernet.org :LOGIN user pass", true).endsWith("[service authentication redacted]") &&
          IrcClient::redact("OPER admin hunter2", true) == "OPER [redacted]" &&
          IrcClient::redact(":NickServ!s@services NOTICE Reader :Invalid password for Reader", false).endsWith("[service notice redacted]") &&
          IrcClient::redact(":irc.example 001 Reader :Welcome", false) == ":irc.example 001 Reader :Welcome" &&
          IrcClient::redact(":alice!a@h PRIVMSG #c :hello", false) == ":alice!a@h PRIVMSG #c :[message, 5 bytes]",
          "redaction covers services, OPER and private text while keeping server numerics");
    return failures ? 1 : 0;
}
