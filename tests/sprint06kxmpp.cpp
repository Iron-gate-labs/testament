#include "xmppsession.h"
#include <QApplication>
#include <QDomElement>
#include <QFormLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSet>
#include <QSpinBox>
#include <QTabWidget>
#include <QXmppPresence.h>
#include <QXmppRosterIq.h>
#include <QXmppDiscoveryIq.h>
#include <QXmppHttpUploadIq.h>
#include <QSslServer>
#include <QSslSocket>
#include <QSslKey>
#include <QXmppServerExtension.h>
#include "xmppworkspace.h"
#include <QElapsedTimer>
#include <QHostAddress>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QThread>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QXmppClient.h>
#include <QXmppTransferManager.h>
#include <QBuffer>
#include <QXmppConfiguration.h>
#include <QXmppMessage.h>
#include <QXmppPasswordChecker.h>
#include <QXmppServer.h>
#include <QXmppPresence.h>
#include <QXmppIq.h>
#include "pinnedhttps.h"
#include <QFuture>
#include <QtConcurrent/QtConcurrentRun>
#include <atomic>
#include <QCryptographicHash>
#include <QXmppEncryptedFileSource.h>
#include <QXmppHttpFileSource.h>
#include <QXmppHash.h>
#include <QXmppFileMetadata.h>
#include <QXmppFileShare.h>
#include <iostream>

// QXmpp before 1.17 (Debian 13) nests the discovery types and carries one form instead of a list.
#if QXMPP_VERSION >= QT_VERSION_CHECK(1, 17, 0)
using DiscoItem = QXmppDiscoItem;
using DiscoIdentity = QXmppDiscoIdentity;
static void setForm(QXmppDiscoveryIq &reply, const QXmppDataForm &form) { reply.setDataForms({form}); }
static void setParticipant(QXmppPresence &presence, const QString &nick) {
    QXmpp::Muc::Item item;
    item.setNick(nick);
    item.setAffiliation(QXmpp::Muc::Affiliation::Member);
    item.setRole(QXmpp::Muc::Role::Participant);
    presence.setMucParticipantItem(item);
}
#else
using DiscoItem = QXmppDiscoveryIq::Item;
using DiscoIdentity = QXmppDiscoveryIq::Identity;
static void setForm(QXmppDiscoveryIq &reply, const QXmppDataForm &form) { reply.setForm(form); }
static void setParticipant(QXmppPresence &presence, const QString &nick) {
    QXmppMucItem item;
    item.setNick(nick);
    item.setAffiliation(QXmppMucItem::MemberAffiliation);
    item.setRole(QXmppMucItem::ParticipantRole);
    presence.setMucItem(item);
}
#endif

class Passwords : public QXmppPasswordChecker {
public:
    int requests = 0;
private:
    bool hasGetPassword() const override { return true; }
    QXmppPasswordReply::Error getPassword(const QXmppPasswordRequest &request,QString &output) override {
        ++requests;
        if (request.username() != "alice" && request.username() != "bob")
            return QXmppPasswordReply::AuthorizationError;
        output = "fixture-only-password";
        return QXmppPasswordReply::NoError;
    }
};
class FixtureRoster : public QXmppServerExtension {
public:
    bool handleStanza(const QDomElement &stanza) override {
        if (stanza.tagName() != "iq" || stanza.attribute("type") != "get" ||
            stanza.firstChildElement("query").namespaceURI() != "jabber:iq:roster") return false;
        const auto requester = stanza.attribute("from");
        const auto contact = requester.startsWith("alice@") ? "bob@localhost" : "alice@localhost";
        QXmppRosterIq::Item item;
        item.setBareJid(contact);
        item.setSubscriptionType(QXmppRosterIq::Item::Both);
        QXmppRosterIq reply;
        reply.setType(QXmppIq::Result);
        reply.setId(stanza.attribute("id"));
        reply.setTo(requester);
        reply.setItems({item});
        server()->sendPacket(reply);
        return true;
    }
};

class FixtureMuc : public QXmppServerExtension {
public:
    QStringList discoveryItems() const override { return {"conference.localhost"}; }
    bool handleStanza(const QDomElement &stanza) override {
        const auto to = stanza.attribute("to");
        const auto from = stanza.attribute("from");
        if (stanza.tagName() == "iq" && stanza.attribute("type") == "get") {
            const auto child = stanza.firstChildElement();
            const auto replyIq = [&](QXmppIq &reply) {
                reply.setType(QXmppIq::Result);
                reply.setId(stanza.attribute("id"));
                reply.setTo(from);
                reply.setFrom(to);
                server()->sendPacket(reply);
                return true;
            };
            if (to == "localhost" && child.namespaceURI() == "http://jabber.org/protocol/disco#items") {
                QXmppDiscoveryIq reply;
                reply.setQueryType(QXmppDiscoveryIq::ItemsQuery);
                DiscoItem item;
                item.setJid("conference.localhost");
                item.setName("Fixture rooms");
                reply.setItems({item});
                return replyIq(reply);
            }
            if (to == "conference.localhost" && child.namespaceURI() == "http://jabber.org/protocol/disco#info") {
                QXmppDiscoveryIq reply;
                reply.setQueryType(QXmppDiscoveryIq::InfoQuery);
                DiscoIdentity identity;
                identity.setCategory("conference");
                identity.setType("text");
                identity.setName("Fixture rooms");
                reply.setIdentities({identity});
                reply.setFeatures({"http://jabber.org/protocol/muc"});
                return replyIq(reply);
            }
            if (to == "conference.localhost" && child.namespaceURI() == "http://jabber.org/protocol/disco#items") {
                QXmppDiscoveryIq reply;
                reply.setQueryType(QXmppDiscoveryIq::ItemsQuery);
                DiscoItem item;
                item.setJid("study@conference.localhost");
                item.setName("Study");
                reply.setItems({item});
                return replyIq(reply);
            }
        }
        if (stanza.tagName() == "presence" && to.startsWith("study@conference.localhost/")) {
            const auto nick = to.section('/', 1);
            QXmppPresence presence;
            presence.setFrom(to);
            presence.setTo(from);
            if (stanza.attribute("type") == "unavailable") {
                presence.setType(QXmppPresence::Unavailable);
                server()->sendPacket(presence);
                occupants.remove(nick);
                return true;
            }
            occupants.insert(nick);
            presence.setType(QXmppPresence::Available);
            setParticipant(presence, nick);
            presence.setMucStatusCodes({110});
            server()->sendPacket(presence);
            QXmppMessage subject;
            subject.setType(QXmppMessage::GroupChat);
            subject.setFrom("study@conference.localhost");
            subject.setTo(from);
            subject.setSubject("Fixture topic");
            server()->sendPacket(subject);
            joined = true;
            lastNick = nick;
            return true;
        }
        if (stanza.tagName() == "message" && stanza.attribute("type") == "groupchat" &&
            to == "study@conference.localhost") {
            QXmppMessage echo;
            echo.setType(QXmppMessage::GroupChat);
            echo.setFrom("study@conference.localhost/" + lastNick);
            echo.setTo(from);
            echo.setBody(stanza.firstChildElement("body").text());
            server()->sendPacket(echo);
            roomMessage = echo.body();
            return true;
        }
        return false;
    }
    bool joined = false;
    QString lastNick;
    QString roomMessage;
    QSet<QString> occupants;
};

class FixtureUpload : public QXmppServerExtension {
public:
    int requests = 0;
    bool handleStanza(const QDomElement &stanza) override {
        if (stanza.tagName() != "iq" || stanza.attribute("type") != "get" ||
            stanza.attribute("to") != "localhost") return false;
        const auto child = stanza.firstChildElement();
        const auto send = [&](auto &reply) {
            reply.setType(QXmppIq::Result);
            reply.setId(stanza.attribute("id"));
            reply.setTo(stanza.attribute("from"));
            reply.setFrom("localhost");
            server()->sendPacket(reply);
            return true;
        };
        if (child.namespaceURI() == "http://jabber.org/protocol/disco#info") {
            QXmppDiscoveryIq reply;
            reply.setQueryType(QXmppDiscoveryIq::InfoQuery);
            DiscoIdentity identity;
            identity.setCategory("store");
            identity.setType("file");
            reply.setIdentities({identity});
            reply.setFeatures({"urn:xmpp:http:upload:0"});
            QXmppDataForm form;
            form.setType(QXmppDataForm::Result);
            form.setFields({{QXmppDataForm::Field::HiddenField,"FORM_TYPE","urn:xmpp:http:upload:0"},
                            {QXmppDataForm::Field::TextSingleField,"max-file-size","8388608"}});
            setForm(reply, form);
            return send(reply);
        }
        if (child.namespaceURI() != "urn:xmpp:http:upload:0") return false;
        ++requests;
        QXmppHttpUploadSlotIq reply;
        reply.setPutUrl(QUrl("https://localhost:25223/upload?slot=fixture"));
        reply.setGetUrl(QUrl("https://localhost:25223/file?slot=fixture"));
        return send(reply);
    }
};

template<class F> bool wait(F predicate) {
    QElapsedTimer timer; timer.start();
    do {
        QCoreApplication::processEvents();
        if (predicate()) return true;
        QThread::msleep(5);
    } while(timer.elapsed() < 7000);
    return false;
}
void require(bool condition, const char *label) {
    std::cout << (condition ? "PASS " : "FAIL ") << label << std::endl;
    if (!condition) std::exit(1);
}
QPushButton *button(QWidget *panel, const QString &text) {
    for (auto *candidate : panel->findChildren<QPushButton *>())
        if (candidate->text() == text) return candidate;
    return nullptr;
}

template<class Widget>
Widget *accountField(QWidget *panel, int row) {
    const auto *form = panel->findChild<QFormLayout *>();
    return form ? qobject_cast<Widget *>(form->itemAt(row, QFormLayout::FieldRole)->widget()) : nullptr;
}

void checkHistory(QWidget *workspace) {
    const auto *tabs = workspace->findChild<QTabWidget *>();
    require(tabs && tabs->count() == 2, "saved account panels restored");
    auto *alice = tabs->widget(0);
    auto *bob = tabs->widget(1);
    const auto left = alice->findChild<QPlainTextEdit *>()->toPlainText();
    const auto right = bob->findChild<QPlainTextEdit *>()->toPlainText();
    require(left.contains("To bob@localhost") && right.contains("From alice@localhost") &&
            left.contains("09D synthetic private message") && right.contains("09D synthetic private message"),
            "account-specific history reloads with direction and peer intact");
    require(button(alice, "Connect")->isEnabled() && button(bob, "Connect")->isEnabled() &&
            accountField<QLineEdit>(alice, 3)->text().isEmpty() &&
            accountField<QLineEdit>(bob, 3)->text().isEmpty(),
            "restored account panels stay offline and store no session passwords");
}

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    app.setOrganizationName("Testament 09D");
    app.setApplicationName("XMPP Fixture");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    if (app.arguments().contains("--check-history")) {
        std::unique_ptr<QWidget> workspace(createXmppWorkspace(nullptr, {}));
        checkHistory(workspace.get());
        return 0;
    }
    require(argc==2,"fixture certificate directory");
    const auto root = QString::fromLocal8Bit(argv[1]);
    const auto ca = QSslCertificate::fromPath(root + "/ca.pem");
    require(ca.size()==1,"test CA");
    Passwords passwords;
    QXmppServer server;
    server.setDomain("localhost");
    server.addExtension(new FixtureRoster);
    auto *muc = new FixtureMuc;
    server.addExtension(muc);
    auto *uploadSlots = new FixtureUpload;
    server.addExtension(uploadSlots);
    server.setPasswordChecker(&passwords);
    server.setLocalCertificate(root + "/leaf.pem");
    server.setPrivateKey(root + "/leaf.key");
    require(server.listenForClients(QHostAddress::LocalHost,25222),"loopback fixture");
    XmppSession untrusted;
    bool badCert=false;
    QObject::connect(&untrusted,&XmppSession::status,[&](const QString &message,bool,bool){
        if (message.contains("certificate")) badCert=true;
    });
    require(!untrusted.connected() && untrusted.connectAccount("alice@localhost","127.0.0.1",25222,"fixture-only-password")
            && wait([&]{return badCert;}) && !untrusted.connected(),"untrusted certificate rejected");

    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setCaCertificates(ca);
    QSslConfiguration::setDefaultConfiguration(tls);
    QTemporaryDir mismatch;
    require(mismatch.isValid(), "isolated mismatched certificate fixture");
    const auto run = [&](const QStringList &arguments) {
        QProcess openssl;
        openssl.setWorkingDirectory(mismatch.path());
        openssl.start("openssl", arguments);
        if (!openssl.waitForFinished(5000)) { openssl.kill(); openssl.waitForFinished(1000); return false; }
        return openssl.exitStatus() == QProcess::NormalExit && openssl.exitCode() == 0;
    };
    QFile extensions(mismatch.filePath("leaf.ext"));
    const QByteArray wrongName("subjectAltName=DNS:wrong.invalid\nextendedKeyUsage=serverAuth\n");
    require(extensions.open(QIODevice::WriteOnly) && extensions.write(wrongName) == wrongName.size(),
            "fixture SAN");
    extensions.close();
    require(run({"req","-new","-key",root+"/leaf.key","-out","leaf.csr","-subj","/CN=wrong.invalid"}) &&
        run({"x509","-req","-in","leaf.csr","-CA",root+"/ca.pem","-CAkey",root+"/ca.key","-set_serial","611",
             "-out","leaf.pem","-days","1","-extfile","leaf.ext"}),"trusted leaf for the wrong hostname");
    QXmppServer badName;
    badName.setDomain("localhost");
    badName.setPasswordChecker(&passwords);
    badName.setLocalCertificate(mismatch.filePath("leaf.pem"));
    badName.setPrivateKey(root + "/leaf.key");
    require(badName.listenForClients(QHostAddress::LocalHost, 25224), "loopback wrong-host endpoint");
    XmppSession rejectName;
    bool rejectedName = false;
    QObject::connect(&rejectName,&XmppSession::status,[&](const QString &message,bool,bool){
        if (message.contains("certificate")) rejectedName = true;
    });
    const auto requests = passwords.requests;
    require(rejectName.connectAccount("alice@localhost","127.0.0.1",25224,"fixture-only-password") &&
        wait([&]{return rejectedName;}) && !rejectName.connected() && requests == passwords.requests,
        "trusted wrong-host certificate rejected before authentication");

    XmppSession session;
    bool authFailed=false, incoming=false,outgoing=false;
    QObject::connect(&session,&XmppSession::status,[&](const QString &message,bool,bool busy){
        if (!busy && message.contains("authentication")) authFailed=true;
    });
    QObject::connect(&session,&XmppSession::message,[&](const QString &jid,const QString &text,bool sent){
        if (jid=="bob@localhost" && sent && text=="from Testament") outgoing=true;
        if (jid=="bob@localhost" && !sent && text=="from fixture") incoming=true;
    });
    require(session.connectAccount("alice@localhost","127.0.0.1",25222,"wrong") &&
            wait([&]{return authFailed;}),"bad credentials rejected");
    require(session.connectAccount("alice@localhost","127.0.0.1",25222,"fixture-only-password") &&
            wait([&]{return session.connected();}),"authenticated TLS connection and explicit reconnect");
    QStringList discoveredRooms;
    QString discoveryNote;
    QObject::connect(&session, &XmppSession::roomsDiscovered, [&](const QStringList &rooms, const QString &note) {
        discoveredRooms = rooms;
        discoveryNote = note;
    });
    bool roomJoined = false;
    QString roomTopic;
    QStringList roomNames;
    QString roomBody;
    QObject::connect(&session, &XmppSession::roomStatus, [&](const QString &room, bool joined) {
        if (room == "study@conference.localhost") roomJoined = joined;
    });
    QObject::connect(&session, &XmppSession::roomTopicChanged, [&](const QString &room, const QString &topic) {
        if (room == "study@conference.localhost") roomTopic = topic;
    });
    QObject::connect(&session, &XmppSession::roomOccupantsChanged, [&](const QString &room, const QStringList &names) {
        if (room == "study@conference.localhost") roomNames = names;
    });
    QObject::connect(&session, &XmppSession::message, [&](const QString &jid, const QString &text, bool) {
        if (jid == "study@conference.localhost") roomBody = text;
    });
    require(session.discoverRooms() && wait([&] { return discoveredRooms.contains("study@conference.localhost"); }),
            "conference room discovery");
    require(session.joinRoom("study@conference.localhost", "alice") &&
            wait([&] { return roomJoined && roomTopic == "Fixture topic" && roomNames.contains("alice"); }),
            "room join reports nickname, occupants and topic");
    require(session.sendMessage("study@conference.localhost", "room fixture") &&
            wait([&] { return roomBody.contains("room fixture") && muc->roomMessage == "room fixture"; }),
            "room message round trip");
    require(session.leaveRoom("study@conference.localhost") && wait([&] { return !roomJoined; }),
            "room leave");
    QXmppClient peer;
    auto *peerTransfers = new QXmppTransferManager;
    peerTransfers->setSupportedMethods(QXmppTransferJob::InBandMethod);
    peer.addExtension(peerTransfers);
    QXmppConfiguration configuration;
    configuration.setUser("bob");
    configuration.setDomain("localhost");
    configuration.setHost("127.0.0.1");
    configuration.setPort(25222);
    configuration.setPassword("fixture-only-password");
    configuration.setStreamSecurityMode(QXmppConfiguration::TLSRequired);
    configuration.setCaCertificates(ca);
    configuration.setAutoReconnectionEnabled(false);
    peer.connectToServer(configuration);
    require(wait([&]{return peer.isConnected();}),"fixture peer authenticated");
    bool gotMessage=false;
    QString testamentJid;
    QObject::connect(&peer,&QXmppClient::messageReceived,[&](const QXmppMessage &message) {
        gotMessage=message.body()=="from Testament";
        testamentJid=message.from();
        peer.sendMessage(message.from(),"from fixture");
    });
    require(session.sendMessage("bob@localhost","from Testament") &&
            wait([&]{return incoming&&outgoing&&gotMessage;}),"private message round trip");
    QSslServer https;
    QFile httpsKey(root+"/leaf.key");
    require(httpsKey.open(QIODevice::ReadOnly),"HTTPS upload fixture key");
    auto httpsConfig = QSslConfiguration::defaultConfiguration();
    httpsConfig.setLocalCertificate(QSslCertificate::fromPath(root+"/leaf.pem").first());
    httpsConfig.setPrivateKey(QSslKey(httpsKey.readAll(),QSsl::Rsa));
    httpsConfig.setPeerVerifyMode(QSslSocket::VerifyNone);
    https.setSslConfiguration(httpsConfig);
    require(https.listen(QHostAddress::LocalHost,25223),"isolated HTTPS upload endpoint");
    int puts = 0, gets = 0;
    QObject::connect(&https,&QSslServer::pendingConnectionAvailable,[&] {
        auto *socket = https.nextPendingConnection();
        QObject::connect(socket,&QIODevice::readyRead,socket,[socket,&puts,&gets] {
            auto request = socket->property("request").toByteArray() + socket->readAll();
            socket->setProperty("request",request);
            if (request.startsWith("GET /redirect.txt HTTP/1.1") && request.endsWith("\r\n\r\n")) {
                socket->write("HTTP/1.1 302 Found\r\nLocation: https://localhost:25223/fixture.txt?token=fixture\r\n"
                              "Content-Length: 0\r\nConnection: close\r\n\r\n");
                socket->disconnectFromHost();
                return;
            }
            if (request.startsWith("GET /fixture.txt?token=fixture HTTP/1.1") && request.endsWith("\r\n\r\n")) {
                ++gets;
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: 12\r\nConnection: close\r\n\r\nfile fixture");
                socket->disconnectFromHost();
                return;
            }
            if (!request.endsWith("file fixture")) return;
            if (request.startsWith("PUT /upload?slot=fixture HTTP/1.1")) ++puts;
            socket->write("HTTP/1.1 201 Created\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
        });
    });
    int approvals = 0;
    bool gotLink = false;
    QObject::connect(&peer,&QXmppClient::messageReceived,[&](const QXmppMessage &message) {
        if (message.body() == "https://localhost:25223/file?slot=fixture") gotLink = true;
    });
    QObject::connect(&session,&XmppSession::httpAttachmentApproval,[&](const QString &host,const QString &jid,qint64 bytes) {
        require(host == "localhost" && jid == "bob@localhost" && bytes == 12,"approval shows host, recipient and size");
        session.approveHttpAttachment(++approvals == 2);
    });
    bool requested = false;
    require(wait([&] {
        if (!requested) requested = session.offerHttpAttachment("bob@localhost","file.txt","file fixture");
        return approvals == 1;
    }) && puts == 0 && !gotLink,"declining a slot sends neither file nor link");
    require(session.offerHttpAttachment("bob@localhost","file.txt","file fixture") &&
            wait([&]{return gotLink;}) && puts == 1 && uploadSlots->requests == 2,
            "confirmed HTTPS upload sends one PUT and one link");

    int incomingOffers = 0;
    QByteArray fetched;
    const auto offerHook = QObject::connect(&session,&XmppSession::attachmentOffered,
        [&](const QString &source,const QString &name,qint64 size) {
            if (source.contains("bob@localhost") && name == "fixture.txt" && size == -1) ++incomingOffers;
        });
    const auto fetchHook = QObject::connect(&session,&XmppSession::attachmentReady,
        [&](const QString &,const QString &name,const QByteArray &bytes) {
            if (name == "fixture.txt") fetched = bytes;
        });
    QXmppMessage outOfBand({},testamentJid,"Shared fixture");
    outOfBand.setType(QXmppMessage::Chat);
    outOfBand.setOutOfBandUrl("https://localhost:25223/fixture.txt?token=fixture");
    require(peer.sendPacket(outOfBand) && wait([&]{return incomingOffers==1;}) && gets==0,
            "incoming out-of-band offer does not fetch before approval");
    session.respondToAttachment(false);
    require(peer.sendPacket(outOfBand) && wait([&]{return incomingOffers==2;}) && gets==0 && fetched.isEmpty(),
            "declining an incoming offer makes no HTTP request");
    session.respondToAttachment(true);
    require(wait([&]{return fetched=="file fixture";}) && gets==1,"one approved GET delivers bounded bytes for staging");
    QObject::disconnect(offerHook);
    QObject::disconnect(fetchHook);

    // XEP-0447 stateless file sharing with XEP-0446 metadata and an XEP-0066 fallback.
    {
        QList<QPair<QString,qint64>> shareOffers;
        QList<QString> statuses;
        QByteArray shared;
        const auto shareHook = QObject::connect(&session,&XmppSession::attachmentOffered,
            [&](const QString &source,const QString &name,qint64 size) {
                if (source.contains("bob@localhost")) shareOffers.append({name,size});
            });
        const auto statusHook = QObject::connect(&session,&XmppSession::attachmentStatus,
            [&](const QString &text,bool) { statuses.append(text); });
        const auto readyHook = QObject::connect(&session,&XmppSession::attachmentReady,
            [&](const QString &,const QString &,const QByteArray &bytes) { shared = bytes; });
        const auto shareMessage = [&](const QByteArray &digest, quint64 size, bool fallback) {
            QXmppMessage message({},testamentJid,"Shared with metadata");
            message.setType(QXmppMessage::Chat);
            QXmppFileMetadata metadata;
            metadata.setFilename(QString::fromUtf8("Psalm notes ✝.txt"));
            metadata.setSize(size);
            QXmppHash hash;
            hash.setAlgorithm(QXmpp::HashAlgorithm::Sha256);
            hash.setHash(digest);
            metadata.setHashes({hash});
            QXmppFileShare share;
            share.setMetadata(metadata);
            share.setHttpSources({QXmppHttpFileSource(QUrl("https://localhost:25223/fixture.txt?token=fixture"))});
            message.setSharedFiles({share});
            if (fallback) message.setOutOfBandUrl("https://localhost:25223/fixture.txt?token=fixture");
            return message;
        };
        const auto good = QCryptographicHash::hash("file fixture", QCryptographicHash::Sha256);
        const int before = gets;
        require(peer.sendPacket(shareMessage(good, 12, true)) && wait([&]{return shareOffers.size()==1;}) &&
                shareOffers.first() == qMakePair(QString("Psalm notes _.txt"), qint64(12)) && gets == before,
                "XEP-0447 share with OOB fallback yields one offer with declared name and size and no request");
        session.respondToAttachment(true);
        require(wait([&]{return shared=="file fixture";}) && gets == before + 1 &&
                statuses.last().contains("matched"), "approved XEP-0447 download verifies the declared SHA-256");
        shared.clear();
        require(peer.sendPacket(shareMessage(QCryptographicHash::hash("other", QCryptographicHash::Sha256), 12, false)) &&
                wait([&]{return shareOffers.size()==2;}), "second share offered");
        session.respondToAttachment(true);
        require(wait([&]{return statuses.last().contains("hash");}) && shared.isEmpty() && gets == before + 2,
                "a hash mismatch discards the download");
        require(peer.sendPacket(shareMessage(good, 9 * 1024 * 1024, false)) &&
                wait([&]{return statuses.last().contains("8 MiB");}) && shareOffers.size() == 2 && gets == before + 2,
                "a declared size above 8 MiB is refused without an offer or request");
        // Cancelling while the host is still being resolved stops the transfer without a request.
        XmppSession::setResolverForTesting([](const QString &) {
            QThread::msleep(600);
            return QList<QHostAddress>{QHostAddress(QHostAddress::LocalHost)};
        });
        require(peer.sendPacket(shareMessage(good, 12, false)) && wait([&]{return shareOffers.size()==3;}), "third share offered");
        const int beforeCancel = gets;
        session.respondToAttachment(true);
        session.cancelAttachment();
        QElapsedTimer settle;
        settle.start();
        while (settle.elapsed() < 1500) app.processEvents(QEventLoop::AllEvents, 20);
        require(shared.isEmpty() && gets == beforeCancel && statuses.last().contains("stopped"),
                "cancelling during host resolution makes no request and stages nothing");
        XmppSession::setResolverForTesting({});
        QObject::disconnect(shareHook);
        QObject::disconnect(statusHook);
        QObject::disconnect(readyHook);
    }
    {
        // Pinned HTTPS retrieval: one resolution, checked addresses only, TLS name preserved.
        QByteArray caPem;
        for (const auto &certificate : QSslConfiguration::defaultConfiguration().caCertificates()) caPem += certificate.toPem();
        auto fetch = [&](const QString &url, bool allowPrivate, const QList<QHostAddress> &answer, qint64 limit = 1024) {
            PinnedFetch request{QUrl(url), allowPrivate, limit, caPem, 20000};
            std::atomic_bool stop{false};
            QFuture<PinnedResult> future = QtConcurrent::run([request, answer, &stop] {
                return pinnedHttpsGet(request, &stop, &XmppSession::privateNetworkAddress,
                                      [answer](const QString &) { return answer; });
            });
            while (!future.isFinished()) app.processEvents(QEventLoop::AllEvents, 20);
            return future.result();
        };
        const int before = gets;
        const QHostAddress loopback(QHostAddress::LocalHost);
        auto refused = fetch("https://files.example.org:25223/fixture.txt?token=fixture", false, {loopback});
        require(refused.refused && refused.body.isEmpty() && gets == before,
                "a public account refuses a host that resolves to loopback before connecting");
        auto mixed = fetch("https://files.example.org:25223/fixture.txt?token=fixture", false,
                           {QHostAddress("203.0.113.7"), loopback});
        auto v6 = fetch("https://files.example.org:25223/fixture.txt?token=fixture", false, {QHostAddress("::1")});
        auto mapped = fetch("https://files.example.org:25223/fixture.txt?token=fixture", false, {QHostAddress("::ffff:127.0.0.1")});
        require(mixed.refused && v6.refused && mapped.refused && gets == before,
                "any private, IPv6 loopback or IPv4-mapped loopback answer refuses the whole host");
        auto pinned = fetch("https://localhost:25223/fixture.txt?token=fixture", true, {loopback});
        require(pinned.error.isEmpty() && pinned.status == 200 && pinned.body == "file fixture" && gets == before + 1 &&
                pinned.pinned == QList<QHostAddress>{loopback}, "the checked address is the one actually used, with TLS for localhost");
        auto rebound = fetch("https://localhost:25223/fixture.txt?token=fixture", true, {QHostAddress("127.0.0.2")});
        require(!rebound.error.isEmpty() && rebound.body.isEmpty() && gets == before + 1,
                "the connection uses only the pinned address, never a fresh system lookup");
        auto wrongName = fetch("https://wrong.example:25223/fixture.txt?token=fixture", true, {loopback});
        require(!wrongName.error.isEmpty() && wrongName.body.isEmpty() && gets == before + 1,
                "pinning keeps TLS hostname verification");
        auto redirect = fetch("https://localhost:25223/redirect.txt", true, {loopback});
        require(redirect.status == 302 && redirect.body.isEmpty() && gets == before + 1, "redirects are not followed");
        auto oversize = fetch("https://localhost:25223/fixture.txt?token=fixture", true, {loopback}, 5);
        require(!oversize.error.isEmpty() && oversize.body.isEmpty(), "the size limit discards an oversized body");
        qputenv("https_proxy", "http://127.0.0.1:9");
        qputenv("HTTPS_PROXY", "http://127.0.0.1:9");
        auto proxied = fetch("https://localhost:25223/fixture.txt?token=fixture", true, {loopback});
        qunsetenv("https_proxy");
        qunsetenv("HTTPS_PROXY");
        require(proxied.status == 200 && proxied.body == "file fixture", "environment proxies are ignored");
    }
    require(XmppSession::fileHostPermitted(QUrl("https://upload.example.org/f"), "xmpp.example.org") &&
            !XmppSession::fileHostPermitted(QUrl("https://127.0.0.1/f"), "xmpp.example.org") &&
            !XmppSession::fileHostPermitted(QUrl("https://[::1]/f"), "xmpp.example.org") &&
            !XmppSession::fileHostPermitted(QUrl("https://192.168.1.4/f"), "xmpp.example.org") &&
            !XmppSession::fileHostPermitted(QUrl("https://10.0.0.8/f"), "xmpp.example.org") &&
            !XmppSession::fileHostPermitted(QUrl("https://169.254.169.254/f"), "xmpp.example.org") &&
            !XmppSession::fileHostPermitted(QUrl("https://[::ffff:127.0.0.1]/f"), "xmpp.example.org") &&
            !XmppSession::fileHostPermitted(QUrl("https://printer.local/f"), "xmpp.example.org") &&
            !XmppSession::fileHostPermitted(QUrl("https://localhost/f"), "xmpp.example.org") &&
            XmppSession::fileHostPermitted(QUrl("https://192.168.1.4/f"), "192.168.1.2") &&
            XmppSession::fileHostPermitted(QUrl("https://localhost/f"), "localhost"),
            "file hosts on loopback or private networks are refused unless the account server is local");
    require(XmppSession::stagingName("../../etc/passwd") == "passwd" &&
            XmppSession::stagingName("..\\secret.txt") == "secret.txt" &&
            XmppSession::stagingName(QString::fromUtf8("фото.jpg")) == "xmpp-attachment.jpg" &&
            XmppSession::stagingName("...") == "xmpp-attachment" &&
            XmppSession::stagingName("report.pdf ") == "report.pdf", "sender file names become safe staging names");

    QByteArray received;
    bool offered = false;
    QObject::connect(&session,&XmppSession::attachmentOffered,[&](const QString &,const QString &name,qint64 bytes) {
        offered = name == "fixture.txt" && bytes == 8;
    });
    QObject::connect(&session,&XmppSession::attachmentReady,[&](const QString &,const QString &,const QByteArray &bytes) {
        received = bytes;
    });
    QBuffer upload;
    upload.setData("from bob");
    require(upload.open(QIODevice::ReadOnly),"fixture upload buffer");
    QXmppTransferFileInfo info;
    info.setName("fixture.txt");
    info.setSize(upload.size());
    auto *sending = peerTransfers->sendFile(testamentJid,&upload,info);
    require(sending && wait([&]{return offered;}) && received.isEmpty(),"XMPP offer waits for explicit approval");
    session.respondToAttachment(true);
    require(wait([&]{return received=="from bob";}),"bounded incoming XMPP in-band attachment");
    QByteArray peerReceived;
    QObject::connect(peerTransfers,&QXmppTransferManager::fileReceived,&peer,[&](QXmppTransferJob *job) {
        auto *buffer = new QBuffer(job);
        if (!buffer->open(QIODevice::WriteOnly)) { job->abort(); return; }
        QObject::connect(job,&QXmppTransferJob::finished,&peer,[&,job,buffer] {
            if (job->error() == QXmppTransferJob::NoError) peerReceived = buffer->data();
            job->deleteLater();
        });
        job->accept(buffer);
    });
    require(session.sendAttachment(peer.configuration().jid(),"fixture.txt","from alice") &&
            wait([&]{return peerReceived=="from alice";}),"outgoing XMPP in-band attachment");
    session.disconnectAccount();
    require(wait([&]{return !session.connected();}),"explicit disconnect");
    peer.disconnectFromServer();
    require(wait([&]{return !peer.isConnected();}), "fixture peer disconnects");

    QSettings().setValue("xmpp/panelIds", QStringList{"original", "bob-fixture"});
    std::unique_ptr<QWidget> workspace(createXmppWorkspace(nullptr, {}));
    auto *tabs = workspace->findChild<QTabWidget *>();
    require(tabs && tabs->count() == 2, "two disposable XMPP UI accounts");
    QHash<QString,QString> connected;
    QObject::connect(&server, &QXmppServer::clientConnected, workspace.get(), [&](const QString &jid) {
        connected.insert(jid.section('/', 0, 0), jid);
    });
    auto *alice = tabs->widget(0);
    auto *bob = tabs->widget(1);
    for (const auto &[page, address] : {std::pair{alice, "alice@localhost"}, std::pair{bob, "bob@localhost"}}) {
        auto *jid = accountField<QLineEdit>(page, 0);
        auto *host = accountField<QLineEdit>(page, 1);
        auto *port = accountField<QSpinBox>(page, 2);
        auto *password = accountField<QLineEdit>(page, 3);
        require(jid && host && port && password && button(page, "Connect"), "account editor available");
        jid->setText(address);
        host->setText("127.0.0.1");
        password->setText("fixture-only-password");
        port->setValue(25222);
        button(page, "Connect")->click();
    }
    require(wait([&]{return button(alice,"Send")->isEnabled() && button(bob,"Send")->isEnabled() &&
                           connected.size() == 2;}), "both Testament account panels connected at once");
    auto *roster = alice->findChild<QListWidget *>();
    require(wait([&]{return roster->count() == 1 && roster->item(0)->text().startsWith("bob@localhost");}),
            "server-provided roster reaches the correct account");
    auto sendPresence = [&](QXmppPresence::Type type) {
        QXmppPresence stanza(type);
        stanza.setFrom(connected.value("bob@localhost"));
        stanza.setTo(connected.value("alice@localhost"));
        return server.sendPacket(stanza);
    };
    require(sendPresence(QXmppPresence::Available) &&
            wait([&]{return roster->count() == 1 && roster->item(0)->text().endsWith("Online");}),
            "directed presence shows online contact");
    require(sendPresence(QXmppPresence::Unavailable) &&
            wait([&]{return roster->count() == 1 && roster->item(0)->text().endsWith("Offline");}),
            "unavailable presence clears online indication");
    const auto inputs = alice->findChildren<QLineEdit *>();
    for (auto *field : inputs) {
        if (field->placeholderText() == "Recipient address") field->setText("bob@localhost");
        if (field->placeholderText() == "Private message") field->setText("09D synthetic private message");
    }
    button(alice, "Send")->click();
    require(wait([&]{return bob->findChild<QPlainTextEdit *>()->toPlainText().contains("09D synthetic private message");}),
            "private message crosses the simultaneous Testament accounts");
    button(alice, "Disconnect")->click();
    require(wait([&]{return button(alice, "Connect")->isEnabled();}) && button(bob, "Send")->isEnabled(),
            "disconnecting one account leaves the other connected");
    button(bob, "Disconnect")->click();
    require(wait([&]{return button(bob, "Connect")->isEnabled();}), "second account shuts down independently");
    QSettings().sync();
    workspace.reset(createXmppWorkspace(nullptr, {}));
    checkHistory(workspace.get());
}
