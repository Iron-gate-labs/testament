#include "ircclient.h"
#include "networkdirectory.h"
#include "fellowshipworkspace.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QNetworkProxy>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTextStream>
#include <QThread>

template <typename Condition> bool until(Condition condition) {
    QElapsedTimer timer; timer.start();
    do {
        QCoreApplication::processEvents();
        if (condition()) return true;
        QThread::msleep(1);
    } while (timer.elapsed()<3000);
    return false;
}

class TlsFixture : public QTcpServer {
public:
    QByteArray received;
    QSslCertificate cert;
    QSslKey key;
    bool started=false;
    QSslSocket *connection=nullptr;
    void incomingConnection(qintptr descriptor) override {
        auto *peer=new QSslSocket(this);
        if (!peer->setSocketDescriptor(descriptor)) { delete peer; return; }
        peer->setLocalCertificate(cert);peer->setPrivateKey(key);
        connect(peer,&QSslSocket::readyRead,this,[this,peer]{received+=peer->readAll();});
        connection=peer;
        peer->startServerEncryption();started=true;
    }
};

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTextStream out(stdout);
    int failures=0;
    auto check=[&](bool ok,const char *label){out<<(ok?"PASS ":"FAIL ")<<label<<Qt::endl;failures+=!ok;};
    check(parseIrc("@time=fixture :alice!u@h PRIVMSG #room :café").args.value(1)=="café" &&
          parseIrc("bad/verb x").verb.isEmpty() && parseIrc("NICK \rfoo").verb.isEmpty(),
          "IRC tags, Unicode and malformed input");
    check(parseIrc("@sample=one\\stwo\\:three :alice NOTICE a :x").tags.value("sample")=="one two;three" &&
          parseIrc("@sample="+QByteArray(700,'a')+" :alice NOTICE a :x").verb=="NOTICE",
          "IRCv3 tag escaping and separate tag byte allowance");
    NetworkEntry entry{"Fixture","127.0.0.1","Reader","reader","Test Reader","local notes",6667,false};
    const auto packed=writeNetworkDirectory({entry});
    check(readNetworkDirectory(packed).value(0).host==entry.host && !packed.contains("password") &&
          readNetworkDirectory("{\"version\":9}").isEmpty(),"versioned directory with no credential fields");
    ScriptureEngine bible;
    check(bible.open(app.arguments().value(1)) &&
          detectScriptureReference(bible,"Please read John 3:16.")=="John 3:16" &&
          detectScriptureReference(bible,"See Matthew 11:28–30 today")=="Matthew 11:28–30" &&
          detectScriptureReference(bible,"Share Ps 23")=="Ps 23" &&
          detectScriptureReference(bible,"a token 19").isEmpty(),"qualified deterministic Scripture recognition");

    QTcpServer server;server.setProxy(QNetworkProxy::NoProxy);
    check(server.listen(QHostAddress::LocalHost,0),"loopback IRC listener");
    IrcClient client;
    check(!server.hasPendingConnections() && !client.ready(),"no automatic connection");
    QByteArray wire;
    QString room,body,names,topic;
    bool action=false,tlsError=false;
    QObject::connect(&client,&IrcClient::message,&app,[&](const QString &r,const QString &,const QString &t,bool ctcp){
        room=r;body=t;action=ctcp;
    });
    QObject::connect(&client,&IrcClient::event,&app,[&](const QString &verb,const QString &,const QStringList &values){
        if(verb=="353") names=values.value(3);
        if(verb=="332") topic=values.value(2);
    });
    check(client.start("127.0.0.1",server.serverPort(),false,"Reader","reader","Test Reader"),"explicit IRC start");
    if(!until([&]{return server.hasPendingConnections();}))return 1;
    auto *peer=server.nextPendingConnection();
    auto received=[&](const QByteArray &part){return until([&]{wire+=peer->readAll();return wire.contains(part);});};
    check(received("USER reader 0 * :Test Reader\r\n")&&wire.contains("NICK Reader")&&wire.contains("CAP LS 302"),
          "registration identity and CAP discovery");
    peer->write(":server CAP * LS :unsupported\r\n:server 001 Reader :welcome\r\nPI");peer->flush();
    check(received("CAP END\r\n")&&until([&]{return client.ready();}),"CAP ends without advertising unsupported options");
    peer->write("NG :split\r\n");peer->flush();
    check(received("PONG :split\r\n"),"fragmented PING/PONG");
    check(client.submit({},"/list") && received("LIST\r\n") && !client.submit({},"/list injected"),
          "channel discovery issues only a bare LIST command");
    check(client.submit({},"/join #room")&&received("JOIN #room\r\n"),"explicit channel join");
    peer->write(":Reader!u@h JOIN :#room\r\n:s 353 Reader = #room :@alice Reader\r\n:s 332 Reader #room :Discussion\r\n"
                ":alice!u@h PRIVMSG Reader :caf\xc3\xa9\r\n");peer->flush();
    check(until([&]{return room=="alice"&&body=="café"&&names.contains("alice")&&topic=="Discussion";}),
          "participants, topic and private Unicode message");
    check(client.submit("#room","/me reads")&&action&&received("PRIVMSG #room :\x01" "ACTION reads\x01"),"explicit CTCP action");
    check(!client.submit("#room","hi\r\nQUIT")&&!client.submit("#room",QString(520,'a')),"injection and byte limits rejected");
    peer->write(":Reader!u@h NICK :Other\r\n");peer->flush();
    check(until([&]{return client.nickname()=="Other";}),"nickname update");
    QString rawOffer;
    QObject::connect(&client,&IrcClient::dccOffer,&app,[&](const QString &peer,const QString &offer) {
        if (peer=="resourcebot") rawOffer=offer;
    });
    check(client.submit({},"/msg resourcebot XDCC SEND #7") &&
          received("PRIVMSG resourcebot :XDCC SEND #7\r\n"),"explicit XDCC command goes to the selected bot");
    QString queueNotice;
    QObject::connect(&client,&IrcClient::privateNotice,&app,[&](const QString &sender,const QString &message) {
        if (sender=="resourcebot") queueNotice=message;
    });
    peer->write(":resourcebot!b@h NOTICE Other :Queued pack #7 at position 2.\r\n");
    peer->flush();
    check(until([&]{return queueNotice=="Queued pack #7 at position 2.";}),
          "direct XDCC queue notice delivered separately from chat");
    peer->write(":resourcebot!b@h PRIVMSG Other :\x01" "DCC SEND test.txt 2130706433 5000 7\x01\r\n");
    peer->flush();
    check(until([&]{return !rawOffer.isEmpty();}) && rawOffer=="DCC SEND test.txt 2130706433 5000 7",
          "IRC emits a received offer for independent approval");
    client.stop();
    check(received("QUIT :Leaving Testament"),"orderly disconnect");
    peer->disconnectFromHost();
    check(until([&]{return !client.ready();}),"offline after disconnect");
    check(client.start("127.0.0.1",server.serverPort(),false,"Reader","reader","Test Reader") &&
          until([&]{return server.hasPendingConnections();}),"explicit reconnect to the same IRC listener");
    if (auto *next = server.nextPendingConnection()) {
        peer = next;
        wire.clear();
        peer->write(":server CAP * LS :unsupported\r\n:server 001 Reader :welcome\r\n");
        peer->flush();
        check(until([&]{return client.ready();}) && client.submit({},"/msg alice reconnect fixture") &&
              received("PRIVMSG alice :reconnect fixture\r\n"),"private message after IRC reconnect");
        peer->abort();
        check(until([&]{return !client.ready();}) && !server.hasPendingConnections(),
              "unexpected IRC disconnect leaves the client offline without auto-reconnect");
    }

    QTcpServer oversized;
    check(oversized.listen(QHostAddress::LocalHost,0),"oversized fixture");
    IrcClient limits;
    check(limits.start("127.0.0.1",oversized.serverPort(),false,"Reader","reader","Test")
          && until([&]{return oversized.hasPendingConnections();}),"bounded client connects");
    if (auto *bad=oversized.nextPendingConnection()) {
        bool rejected=false;
        QObject::connect(&limits,&IrcClient::status,&app,[&](const QString &msg,bool){
            rejected|=msg.contains("line exceeded");
        });
        bad->write(QByteArray(2048,'x'));bad->flush();
        check(until([&]{return rejected;}),"oversized server line terminates connection");
    }

    if (QSslSocket::supportsSsl()) {
        TlsFixture tls;tls.setProxy(QNetworkProxy::NoProxy);
        QFile cert(app.arguments().value(2)),key(app.arguments().value(3));
        if (!cert.open(QIODevice::ReadOnly)||!key.open(QIODevice::ReadOnly))return 1;
        tls.cert=QSslCertificate(cert.readAll());tls.key=QSslKey(key.readAll(),QSsl::Rsa);
        check(!tls.cert.isNull()&&!tls.key.isNull()&&tls.listen(QHostAddress::LocalHost,0),"untrusted TLS fixture");
        IrcClient security;
        QObject::connect(&security,&IrcClient::status,&app,[&](const QString &message,bool online){
            if (!online && !message.startsWith("Connecting")) tlsError=true;
        });
        check(security.start("127.0.0.1",tls.serverPort(),true,"PrivateNick","privateuser","Local fixture","fixture","secret") &&
              until([&]{return tls.started&&tlsError;})&&!security.ready()&&tls.received.isEmpty(),
              "TLS verification failure sends no IRC registration and never downgrades");
    } else {
        out<<"TLS test unavailable: Qt TLS backend missing"<<Qt::endl;
        ++failures;
    }
    check(!client.start("127.0.0.1",server.serverPort(),false,"Reader","reader","Fixture","account","secret"),
          "SASL credentials rejected before any plaintext connection");
    const auto defaultTls=QSslConfiguration::defaultConfiguration();
    QFile trustedCert(app.arguments().value(4)),trustedKey(app.arguments().value(5));
    if (!trustedCert.open(QIODevice::ReadOnly) || !trustedKey.open(QIODevice::ReadOnly)) return 1;
    const QSslCertificate cert(trustedCert.readAll());
    const QSslKey key(trustedKey.readAll(),QSsl::Rsa);
    auto testTls=defaultTls;
    testTls.addCaCertificate(cert);
    QSslConfiguration::setDefaultConfiguration(testTls);
    for (const bool success : {true,false}) {
        TlsFixture tls;
        tls.setProxy(QNetworkProxy::NoProxy);
        tls.cert=cert; tls.key=key;
        if (!tls.listen(QHostAddress::LocalHost,0)) return 1;
        IrcClient secure;
        QString status, exposed;
        QDateTime timestamp;
        QObject::connect(&secure,&IrcClient::status,&app,[&](const QString &message,bool){status=message;});
        QObject::connect(&secure,&IrcClient::event,&app,[&](const QString &,const QString &,const QStringList &args){
            exposed+=args.join(' ');
        });
        QObject::connect(&secure,&IrcClient::message,&app,[&](const QString &,const QString &,const QString &,bool,const QDateTime &time){
            timestamp=time;
        });
        const QString secret(294,'x');
        check(secure.start("127.0.0.1",tls.serverPort(),true,"Local","user","Fixture","test",secret) &&
              until([&]{return tls.received.contains("CAP LS 302\r\n");}), "verified TLS IRC connection");
        if (!tls.connection) return 1;
        tls.connection->write(":s CAP * LS * :message-tags server-time unknown\r\n"
                              ":s CAP * LS :multi-prefix sasl=PLAIN,EXTERNAL\r\n");
        check(until([&]{return tls.received.contains("CAP REQ :message-tags server-time multi-prefix sasl\r\n");}) &&
              !tls.received.contains("CAP END"), "multiline CAP advertises only supported features");
        tls.connection->write(":s CAP * ACK :message-tags server-time multi-prefix sasl\r\n");
        check(until([&]{return tls.received.contains("AUTHENTICATE PLAIN\r\n");}), "SASL PLAIN selected after CAP ACK");
        tls.connection->write("AUTHENTICATE +\r\n");
        const QByteArray payload=QByteArray("\0test\0",6)+secret.toLatin1();
        check(until([&]{return tls.received.contains("AUTHENTICATE "+payload.toBase64()+"\r\nAUTHENTICATE +\r\n");}) &&
              !secure.ready(), "400-byte SASL payload is terminated correctly over TLS");
        if (success) {
            tls.connection->write(":s 903 Local :Success\r\n:s 001 Local :Welcome\r\n");
            check(until([&]{return secure.ready()&&tls.received.contains("CAP END\r\n");}), "SASL success releases registration");
            tls.connection->write("@time=2026-11-28T18:00:00.000Z :alice!u@h PRIVMSG Local :hello\r\n");
            check(until([&]{return timestamp.isValid();}) && timestamp.toUTC().time()==QTime(18,0),
                  "negotiated server-time reaches displayed message");
            secure.stop();
        } else {
            tls.connection->write(":s 904 Local :secret from fixture\r\n:s 001 Local :Welcome\r\n");
            check(until([&]{return status.contains("SASL authentication failed");}) && !secure.ready() &&
                  exposed.isEmpty() && !status.contains("secret") && !tls.received.contains("CAP END"),
                  "SASL failure is redacted and does not fall back");
        }
    }
    QSslConfiguration::setDefaultConfiguration(defaultTls);
    return failures?1:0;
}
