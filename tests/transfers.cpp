#include "transferqueue.h"
#include "ftpfixture.h"
#include "modulestore.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDir>
#include <QProcess>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QSslSocket>
#include <QSslConfiguration>
#include <QSslKey>
#include <QThread>
#include <QtEndian>
#include <iostream>

template<typename F> bool until(F done) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed()<4000) {
        QCoreApplication::processEvents();
        if (done()) return true;
        QThread::msleep(2);
    }
    return done();
}

class UntrustedServer : public QTcpServer {
public:
    QSslCertificate cert;
    QSslKey key;
    QByteArray traffic;
    bool replyWithPayload=false;
    void incomingConnection(qintptr fd) override {
        auto *peer=new QSslSocket(this);
        if (!peer->setSocketDescriptor(fd)) { delete peer; return; }
        peer->setLocalCertificate(cert);
        peer->setPrivateKey(key);
        connect(peer,&QIODevice::readyRead,this,[this,peer] {
            traffic+=peer->readAll();
            if (replyWithPayload && traffic.contains("\r\n\r\n")) {
                peer->write("HTTP/1.1 200 OK\r\nContent-Length: 8\r\nConnection: close\r\n\r\nverified");
                peer->disconnectFromHost();
            }
        });
        peer->startServerEncryption();
    }
};

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto arguments=app.arguments();
    if (arguments.size()==5 && arguments.at(1)=="--recover-after-kill") {
        TransferQueue child(arguments.at(2));
        const auto active=child.addUrl(QUrl(arguments.at(3)),{},true);
        const auto queued=child.addUrl(QUrl(arguments.at(4)),{},true);
        if (active.isEmpty() || queued.isEmpty() || !child.start(active) || !child.start(queued) ||
            !until([&] {
                const auto jobs=child.jobs();
                return jobs.size()==2 && jobs[0].received>0 && jobs[1].state=="Queued";
            })) return 1;
        std::cout<<"HTTP_CRASH_READY"<<std::endl;
        return app.exec();
    }
    QTemporaryDir profile;
    if (!profile.isValid() || argc<5) return 1;
    const auto staging=profile.filePath("staging");
    int failures=0;
    const auto check=[&](bool ok,const char *what) {
        std::cout<<(ok?"PASS ":"FAIL ")<<what<<'\n';
        failures+=!ok;
    };
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost)) return 1;
    const QByteArray text="An offline study resource fixture.";
    const QJsonObject module{{"version",1},{"type","utf8-text"},{"id","download-fixture"},
        {"category","Historical resources"},{"name","Download fixture"},{"edition","1"},
        {"language","English"},{"publisher","Loopback fixture"},{"source","https://example.invalid/"},
        {"license","CC0"},{"payload","resource.txt"},
        {"sha256",QString::fromLatin1(QCryptographicHash::hash(text,QCryptographicHash::Sha256).toHex())}};
    const auto pack=QJsonDocument(QJsonObject{{"format","testament-text-pack"},{"version",1},{"resource",module},
        {"size",double(text.size())},{"payload",QString::fromLatin1(text.toBase64())}}).toJson(QJsonDocument::Compact);
    auto second=module;
    second["id"]="second-download-fixture";
    auto third=module;
    third["id"]="third-download-fixture";
    const auto member=[&](const QJsonObject &manifest) {
        return QJsonObject{{"manifest",manifest},{"size",double(text.size())},{"data",QString::fromLatin1(text.toBase64())}};
    };
    const auto collection=QJsonDocument(QJsonObject{{"format","testament-resource-pack"},{"version",2},
        {"id","download-collection"},{"title","Downloaded fixture"},{"packVersion","1"},{"created","2026-11-29"},
        {"resources",QJsonArray{member(second),member(third)}}}).toJson(QJsonDocument::Compact);
    int rejectRangeStarts=0;
    int interruptionRequests = 0;
    int requests=0;
    QObject::connect(&server,&QTcpServer::newConnection,&app,[&] {
        auto *peer=server.nextPendingConnection();
        QObject::connect(peer,&QIODevice::readyRead,peer,[&,peer] {
            const auto bytes=peer->property("request").toByteArray()+peer->readAll();
            peer->setProperty("request",bytes);
            if (!bytes.contains("\r\n\r\n")) return;
            ++requests;
            if (bytes.startsWith("GET /resource.tpack ") || bytes.startsWith("GET /collection.tpack ")) {
                const auto &payload=bytes.startsWith("GET /collection") ? collection : pack;
                peer->write("HTTP/1.1 200 OK\r\nContent-Length: "+QByteArray::number(payload.size())+
                            "\r\nConnection: close\r\n\r\n"+payload);
                peer->disconnectFromHost();
                return;
            }
            if (bytes.startsWith("GET /reject-range ")) {
                if (bytes.toLower().contains("\r\nrange:")) {
                    peer->write("HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    peer->disconnectFromHost();
                } else if (rejectRangeStarts++ == 0) {
                    peer->write("HTTP/1.1 200 OK\r\nContent-Length: 7\r\nETag: \"fixture-v1\"\r\n\r\npay");
                } else {
                    peer->write("HTTP/1.1 200 OK\r\nContent-Length: 7\r\nConnection: close\r\n\r\nupdated");
                    peer->disconnectFromHost();
                }
                return;
            }
            if (bytes.startsWith("GET /resume") || bytes.startsWith("GET /changed") || bytes.startsWith("GET /invalid")) {
                if (!bytes.toLower().contains("\r\nrange:")) {
                    peer->write("HTTP/1.1 200 OK\r\nContent-Length: 7\r\nETag: \"fixture-v1\"\r\n\r\npay");
                    return;
                }
                if (bytes.startsWith("GET /changed"))
                    peer->write("HTTP/1.1 200 OK\r\nContent-Length: 7\r\nETag: \"fixture-v2\"\r\nConnection: close\r\n\r\nupdated");
                else if (bytes.startsWith("GET /invalid"))
                    peer->write("HTTP/1.1 206 Partial Content\r\nContent-Length: 4\r\nContent-Range: bytes 2-5/7\r\n"
                                "ETag: \"fixture-v1\"\r\nConnection: close\r\n\r\nload");
                else if (bytes.toLower().contains("\r\nrange: bytes=3-") &&
                         bytes.toLower().contains("\r\nif-range: \"fixture-v1\""))
                    peer->write("HTTP/1.1 206 Partial Content\r\nContent-Length: 4\r\nContent-Range: bytes 3-6/7\r\n"
                                "ETag: \"fixture-v1\"\r\nConnection: close\r\n\r\nload");
                peer->disconnectFromHost();
                return;
            }
            if (bytes.startsWith("GET /interrupted ")) {
                const QByteArray payload = ++interruptionRequests == 1 ? "pay" : "payload";
                peer->write("HTTP/1.1 200 OK\r\nContent-Length: 7\r\nETag: \"fixture-v1\"\r\nConnection: close\r\n\r\n" + payload);
                peer->disconnectFromHost();
                return;
            }
            if (bytes.startsWith("GET /hang ")) {
                peer->write("HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\npartial");
                return;
            }
            if (bytes.startsWith("GET /redirect ")) {
                peer->write("HTTP/1.1 302 Found\r\nLocation: /payload.txt\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                peer->disconnectFromHost();
                return;
            }
            if (bytes.startsWith("GET /cross ")) {
                peer->write("HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:1/untrusted\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                peer->disconnectFromHost();
                return;
            }
            if (bytes.startsWith("GET /unknown ")) {
                peer->write("HTTP/1.1 200 OK\r\nConnection: close\r\n\r\nunknown");
                peer->disconnectFromHost();
                return;
            }
            peer->write("HTTP/1.1 200 OK\r\nContent-Length: 7\r\nConnection: close\r\n\r\npay");
            QTimer::singleShot(15,peer,[peer]{ peer->write("load"); peer->disconnectFromHost(); });
        });
    });
    const auto url=[&](const QString &path) {
        return QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())+path);
    };
    QString recovered, pausedForRestart, rememberedPause;
    {
        TransferQueue queue(staging);
        const auto find=[&](const QString &id) {
            for (auto row:queue.jobs()) if (row.id==id) return row;
            return TransferJob{};
        };
        const auto done=[&](const QString &id,const QString &state) {
            return until([&]{return find(id).state==state;});
        };
        const auto hanging=queue.addUrl(url("hang"));
        const auto good=queue.addUrl(url("redirect"));
        TransferQueue competing(staging);
        check(competing.jobs().isEmpty() && competing.addUrl(url("redirect")).isEmpty(),
              "live queue owner excludes a competing writer");
        check(queue.addUrl(url("redirect"))==good && queue.jobs().size()==2,
              "duplicate pending HTTP URL and verification constraints reuse one job");
        check(!hanging.isEmpty() && !good.isEmpty() && requests==0,"queue creation opens no connections");
        check(queue.start(hanging) && queue.start(good) && until([&]{return find(hanging).received==7;}) &&
              requests==1 && find(good).state=="Queued","one active job and streaming progress");
        queue.cancel(hanging);
        check(find(hanging).state=="Cancelled" && !QFile::exists(queue.destination(hanging)) &&
              done(good,"Completed") && find(good).received==7 && requests==3,"cancel and same-origin redirect");
        QFile file(queue.destination(good));
        check(file.open(QIODevice::ReadOnly) && file.readAll()=="payload","fragmented response committed intact");
        const auto interrupted = queue.addUrl(url("interrupted"));
        check(queue.start(interrupted) && done(interrupted, "Failed") &&
              !QFile::exists(queue.destination(interrupted)) && !queue.hasPartial(interrupted),
              "truncated connection does not publish a payload or resumable checkpoint");
        check(queue.start(interrupted) && done(interrupted, "Completed") && interruptionRequests == 2,
              "explicit retry after disconnect completes from the beginning");
        QFile retried(queue.destination(interrupted));
        check(retried.open(QIODevice::ReadOnly) && retried.readAll() == "payload",
              "interrupted transfer retry publishes exact bytes");
        ModuleStore library(profile.filePath("module-store"));
        const auto stagedPack=queue.addUrl(url("resource.tpack"));
        check(queue.start(stagedPack) && done(stagedPack,"Completed") &&
              queue.format(stagedPack)=="Testament text pack" && library.installed().isEmpty(),
              "successful download remains staged until explicit import");
        const auto verifiedPack=queue.verifiedPath(stagedPack);
        check(!verifiedPack.isEmpty() && !library.previewPack(verifiedPack).isEmpty() &&
              library.installPack(verifiedPack) && library.installed().size()==1 &&
              library.readText(library.installed().front())==QString::fromUtf8(text),
              "verified staged pack flows through the existing offline Library installer");
        const auto collectionId=queue.addUrl(url("collection.tpack"),
            QString::fromLatin1(QCryptographicHash::hash(collection,QCryptographicHash::Sha256).toHex()));
        check(queue.start(collectionId) && done(collectionId,"Completed") && library.installed().size()==1 &&
              library.packResources(queue.verifiedPath(collectionId)).size()==2,
              "checksum-pinned collection download stages without installation");
        check(library.installPack(queue.verifiedPath(collectionId),{"third-download-fixture"}) &&
              library.installed().size()==2,"staged collection uses the explicit selected-resource import path");
        const auto wrongSize=queue.addUrl(url("collection.tpack"),
            QString::fromLatin1(QCryptographicHash::hash(collection,QCryptographicHash::Sha256).toHex()),false,collection.size()+1);
        check(queue.start(wrongSize) && done(wrongSize,"Failed") && queue.verifiedPath(wrongSize).isEmpty(),
              "catalog size mismatch rejects publication even with a matching checksum");
        const auto unknown=queue.addUrl(url("unknown"));
        check(queue.start(unknown) && done(unknown,"Completed") && find(unknown).total==-1,"unknown content length");
        const auto cross=queue.addUrl(url("cross"));
        check(queue.start(cross) && done(cross,"Failed") && find(cross).error.contains("Redirect"),"origin change rejected");
        const auto bad=queue.addUrl(url("payload.txt?token=fixture-secret"),QString(64,'0'));
        check(queue.start(bad) && done(bad,"Failed") && !QFile::exists(queue.destination(bad)) &&
              queue.start(bad) && done(bad,"Failed") && find(bad).attempts==2,"checksum mismatch and retry");
        auto input=QFile(profile.filePath("Résumé.txt"));
        if (!input.open(QIODevice::WriteOnly)) return 1;
        input.write("local fixture");
        input.close();
        const auto local=queue.addLocal(input.fileName());
        check(queue.start(local) && done(local,"Completed") && QFile::exists(input.fileName()),"explicit Unicode local copy preserves source");
        QFile oversized(profile.filePath("large.txt"));
        if (!oversized.open(QIODevice::WriteOnly) || !oversized.resize(513LL*1024*1024)) return 1;
        oversized.close();
        const auto tooBig=queue.addLocal(oversized.fileName());
        check(queue.start(tooBig) && done(tooBig,"Failed") && !QFile::exists(queue.destination(tooBig)),"staging size limit");

        const auto offer=parseDccSend("DCC SEND \"Example file.txt\" 2130706433 5000 7");
        check(offer.name=="Example file.txt" && offer.address==QHostAddress::LocalHost &&
              !allowedDccEndpoint(offer.address) && !allowedDccEndpoint(QHostAddress("192.168.1.2")) &&
              parseDccSend("DCC SEND ../file 2130706433 5000 7").port==0,
              "DCC parsing rejects unsafe filenames and unapproved private destinations");
        QTcpServer dcc;
        if (!dcc.listen(QHostAddress::LocalHost)) return 1;
        int connections=0; bool holdOpen=false; QByteArray acknowledgements; QByteArray content="payload";
        QObject::connect(&dcc,&QTcpServer::newConnection,&app,[&] {
            auto *peer=dcc.nextPendingConnection();
            ++connections;
            peer->write(content.left(3));
            QTimer::singleShot(10,peer,[&,peer] { peer->write(content.mid(3)); });
            QObject::connect(peer,&QIODevice::readyRead,peer,[&,peer] {
                acknowledgements+=peer->readAll();
                if (!holdOpen && acknowledgements.size()>=4 &&
                    qFromBigEndian<quint32>(acknowledgements.constData()+acknowledgements.size()-4)==quint32(content.size()))
                    peer->disconnectFromHost();
            });
        });
        const DccOffer localOffer{"resource.txt",QHostAddress(QHostAddress::LocalHost),dcc.serverPort(),7};
        check(queue.addDcc(localOffer).isEmpty(),"ordinary DCC acquisition rejects loopback");
        const auto requestId=queue.requestXdcc("resourcebot","Fixture IRC",12,"resource.txt");
        check(!queue.noteXdccQueue("resourcebot","Other IRC","Queued pack #12 at position 2.") &&
              !queue.noteXdccQueue("unrelatedbot","Fixture IRC","Queued pack #12 at position 2.") &&
              !queue.noteXdccQueue("resourcebot","Fixture IRC","Queued pack #8 at position 2.") &&
              !queue.noteXdccQueue("resourcebot","Fixture IRC","Unrecognized queue output") &&
              queue.noteXdccQueue("resourcebot","Fixture IRC","Queued pack #12 at position 2.") &&
              queue.noteXdccQueue("resourcebot","Fixture IRC","Pack #12 queued (position 2).") &&
              find(requestId).note=="Bot reports queue position 2.",
              "XDCC notices require matching network, sender and pack");
        DccOffer attributed=localOffer;
        attributed.sender="resourcebot";
        attributed.network="Other IRC";
        const auto unrelated=queue.addDcc(attributed,true);
        check(!unrelated.isEmpty() && unrelated!=requestId && find(requestId).state=="Awaiting remote offer",
              "unrelated network cannot claim an XDCC request");
        queue.cancel(unrelated);
        attributed.network="Fixture IRC";
        const auto accepted=queue.addDcc(attributed,true);
        check(accepted==requestId && !requestId.isEmpty(),"explicit offer matches XDCC network, bot and filename");
        check(!accepted.isEmpty() && connections==0 && queue.start(accepted) && done(accepted,"Completed") &&
              qFromBigEndian<quint32>(acknowledgements.constData()+acknowledgements.size()-4)==7,
              "explicit fixture authorization, streamed DCC and cumulative acknowledgement");
        acknowledgements.clear(); content="short";
        const auto shortJob=queue.addDcc(localOffer,true);
        check(queue.start(shortJob) && done(shortJob,"Failed") && !QFile::exists(queue.destination(shortJob)),
              "DCC incomplete payload never enters staging");

        holdOpen=true; content="partial";
        const auto interruptedDcc=queue.addDcc({"interrupted.txt",localOffer.address,localOffer.port,12},true);
        check(queue.start(interruptedDcc) && until([&]{return find(interruptedDcc).received>0;}),"DCC transfer is interruptible");
        queue.cancel(interruptedDcc);
        check(find(interruptedDcc).state=="Cancelled" && !QFile::exists(queue.destination(interruptedDcc)),
              "cancelled DCC has no finalized file");

        const auto paused=[&](const QString &path,bool remember=false) {
            const auto id=queue.addUrl(url(path),{},remember);
            if (!queue.start(id) || !until([&]{return queue.canPause(id);}) || !queue.pause(id)) return QString{};
            return id;
        };
        const auto resume=paused("resume");
        check(!resume.isEmpty() && queue.start(resume) && done(resume,"Completed"),"strong ETag and exact ranges permit resume");
        QFile resumed(queue.destination(resume));
        check(resumed.open(QIODevice::ReadOnly) && resumed.readAll()=="payload","resumed bytes reconstruct exact payload");
        const auto changed=paused("changed");
        check(queue.start(changed) && done(changed,"Completed"),"zero-offset restart on full 200 response");
        QFile restarted(queue.destination(changed));
        check(restarted.open(QIODevice::ReadOnly) && restarted.readAll()=="updated","changed representation is never appended");
        const auto rejected=paused("reject-range");
        check(queue.start(rejected) && done(rejected,"Completed"),"HTTP 416 retries once without Range");
        QFile retryFull(queue.destination(rejected));
        check(retryFull.open(QIODevice::ReadOnly) && retryFull.readAll()=="updated" && rejectRangeStarts==2,
              "HTTP 416 fallback publishes only exact full response bytes");
        const auto invalid=paused("invalid");
        check(queue.start(invalid) && done(invalid,"Failed") && queue.hasPartial(invalid) &&
              !QFile::exists(queue.destination(invalid)) && queue.discardPartial(invalid),
              "incorrect Content-Range rejects activation and allows explicit discard");
        rememberedPause=paused("resume",true);
        pausedForRestart=paused("resume?private=token",true);
        check(!pausedForRestart.isEmpty(),"persistent partial prepared for restart");
        QFile cert(QString::fromLocal8Bit(argv[1])),key(QString::fromLocal8Bit(argv[2]));
        if (!cert.open(QIODevice::ReadOnly) || !key.open(QIODevice::ReadOnly)) return 1;
        UntrustedServer tls;
        tls.cert=QSslCertificate(cert.readAll()); tls.key=QSslKey(key.readAll(),QSsl::Rsa);
        if (!tls.listen(QHostAddress::LocalHost)) return 1;
        const auto secure=queue.addUrl(QUrl(QString("https://127.0.0.1:%1/content").arg(tls.serverPort())));
        check(queue.start(secure) && done(secure,"Failed") && tls.traffic.isEmpty(),"untrusted TLS sends no HTTP request");
        UntrustedServer trusted;
        QFile trustedCert(QString::fromLocal8Bit(argv[3])),trustedKey(QString::fromLocal8Bit(argv[4]));
        if (!trustedCert.open(QIODevice::ReadOnly) || !trustedKey.open(QIODevice::ReadOnly)) return 1;
        trusted.cert=QSslCertificate(trustedCert.readAll());
        trusted.key=QSslKey(trustedKey.readAll(),QSsl::Rsa);
        trusted.replyWithPayload=true;
        auto config=QSslConfiguration::defaultConfiguration();
        const auto baseline=config;
        config.addCaCertificate(trusted.cert);
        QSslConfiguration::setDefaultConfiguration(config);
        if (!trusted.listen(QHostAddress::LocalHost)) return 1;
        const auto https=queue.addUrl(QUrl(QString("https://127.0.0.1:%1/content.txt").arg(trusted.serverPort())));
        check(queue.start(https) && done(https,"Completed") && !queue.verifiedPath(https).isEmpty(),
              "verified HTTPS loopback and rechecked staging digest");
        QSslConfiguration::setDefaultConfiguration(baseline);
        QFile altered(queue.destination(https));
        if (altered.open(QIODevice::WriteOnly|QIODevice::Truncate)) { altered.write("alteredd"); altered.close(); }
        check(queue.verifiedPath(https).isEmpty(),"changed staged bytes blocked before import");

        check(queue.addUrl(QUrl("ftp://user:secret@127.0.0.1/file")).isEmpty() &&
              queue.addUrl(QUrl("ftps://127.0.0.1/%2e%2e/file")).isEmpty() &&
              queue.addUrl(QUrl("ftp://127.0.0.1/folder%2Ffile")).isEmpty() &&
              queue.addUrl(QUrl("ftp://127.0.0.1/file;type=d")).isEmpty() &&
              queue.addUrl(QUrl("ftp://127.0.0.1/")).isEmpty(),"malformed FTP paths and plaintext credentials rejected");
        FtpFixture ftp;
        if (!ftp.listen()) return 1;
        const auto passive=queue.addUrl(ftp.url("ftp"));
        check(queue.start(passive) && done(passive,"Completed") && ftp.commands.contains("EPSV") &&
              !ftp.commands.contains("PORT ") && QFileInfo(queue.verifiedPath(passive)).size()==7,
              "passive anonymous FTP stages exact payload");
        ftp.hold=true;
        const auto cancelFtp=queue.addUrl(ftp.url("ftp"));
        check(queue.start(cancelFtp) && until([&]{return find(cancelFtp).received==7;}),"FTP reports progress");
        queue.cancel(cancelFtp);
        ftp.hold=false;
        check(find(cancelFtp).state=="Cancelled" && !QFile::exists(queue.destination(cancelFtp)) &&
              queue.start(cancelFtp) && done(cancelFtp,"Completed") &&
              queue.destination(cancelFtp)!=queue.destination(passive),
              "FTP cancellation and retry avoid destination conflicts");
        FtpFixture ftps;
        if (!ftps.listen(trusted.cert,trusted.key)) return 1;
        auto secureFtp=ftps.url("ftps");
        secureFtp.setUserName("fixture-account");
        secureFtp.setPassword("fixture-ftps-secret");
        const auto tlsFtp=queue.addUrl(secureFtp,{},true);
        check(queue.start(tlsFtp) && done(tlsFtp,"Failed") && ftps.commands.isEmpty(),
              "untrusted FTPS certificate rejected before login");
        const bool hadBundle=qEnvironmentVariableIsSet("CURL_CA_BUNDLE");
        const auto bundle=qgetenv("CURL_CA_BUNDLE");
        qputenv("CURL_CA_BUNDLE",QFile::encodeName(QString::fromLocal8Bit(argv[3])));
        const auto secureRetry=queue.start(tlsFtp) && done(tlsFtp,"Completed");
        FtpFixture wrongIdentity;
        if (!wrongIdentity.listen(tls.cert,tls.key)) return 1;
        qputenv("CURL_CA_BUNDLE",QFile::encodeName(QString::fromLocal8Bit(argv[1])));
        const auto mismatch=queue.addUrl(wrongIdentity.url("ftps"));
        check(queue.start(mismatch) && done(mismatch,"Failed") &&
              find(mismatch).error.contains("hostname") && wrongIdentity.commands.isEmpty(),
              "FTPS rejects trusted certificate with the wrong hostname");
        const auto noDowngrade=queue.addUrl(ftp.url("ftps"));
        check(queue.start(noDowngrade) && done(noDowngrade,"Failed") &&
              !QFile::exists(queue.destination(noDowngrade)),"FTPS cannot downgrade to plaintext FTP");
        if (hadBundle) qputenv("CURL_CA_BUNDLE",bundle);
        else qunsetenv("CURL_CA_BUNDLE");
        check(secureRetry && ftps.commands.contains("PROT P") && ftps.encryptedData &&
              QFileInfo(queue.verifiedPath(tlsFtp)).size()==7,"trusted FTPS protects control and passive data");
        QFile ftpJournal(staging+"/queue.json");
        check(ftpJournal.open(QIODevice::ReadOnly) && !ftpJournal.readAll().contains("fixture-ftps-secret"),
              "FTPS credentials remain out of the persistent journal");
        const auto conflict=queue.addUrl(ftp.url("ftp"));
        const auto conflictPath=queue.destination(conflict);
        QDir().mkpath(QFileInfo(conflictPath).absolutePath());
        QFile planted(conflictPath);
        if (!planted.open(QIODevice::WriteOnly)) return 1;
        planted.write("keep");
        planted.close();
        check(queue.start(conflict) && done(conflict,"Failed") && planted.open(QIODevice::ReadOnly) &&
              planted.readAll()=="keep","FTP refuses an occupied staging destination");

        recovered=queue.addUrl(url("hang"));
        check(queue.start(recovered) && until([&]{return find(recovered).received>0;}),"interrupted fixture started");
    }
    const auto count=requests;
    TransferQueue reopened(staging);
    bool interrupted=false;
    for (const auto &entry:reopened.jobs()) if (entry.id==recovered)
        interrupted=entry.state=="Interrupted" && !QFile::exists(reopened.destination(recovered));
    QFile journal(staging+"/queue.json");
    check(interrupted && requests==count && journal.open(QIODevice::ReadOnly) && !journal.readAll().contains("fixture-secret"),
          "restart recovery does not reconnect or persist URL secrets");
    check(!reopened.start(pausedForRestart) && reopened.hasPartial(pausedForRestart) &&
          reopened.start(pausedForRestart,url("resume?private=token")) &&
          until([&] { for (const auto &entry:reopened.jobs()) if (entry.id==pausedForRestart)
              return entry.state=="Completed"; return false; }),
          "persistent partial resumes only after the URL is explicitly reentered");
    check(!rememberedPause.isEmpty() && reopened.hasPartial(rememberedPause) && reopened.start(rememberedPause) &&
          until([&] { for (const auto &entry:reopened.jobs()) if (entry.id==rememberedPause)
              return entry.state=="Completed"; return false; }),
          "opted-in public URL resumes after restart without re-entry");
    check(journal.seek(0) && !journal.readAll().contains("private=token") &&
          !TransferQueue::mayRememberUrl(url("resume#secret")),
          "query and fragment prevent source persistence even when opted in");
    const auto crashRoot=profile.filePath("crash");
    QProcess child;
    child.start(app.applicationFilePath(), {"--recover-after-kill", crashRoot,
                                             url("hang").toString(), url("resource.tpack").toString()});
    QByteArray marker;
    const bool ready=until([&] {
        marker+=child.readAllStandardOutput();
        return marker.contains("HTTP_CRASH_READY");
    });
    const int dispatched=requests;
    child.kill();
    check(ready && child.waitForFinished(4000) && child.exitStatus()==QProcess::CrashExit,
          "force terminate HTTP process with active and queued jobs");
#ifdef Q_OS_LINUX
    check(QFileInfo(crashRoot+"/queue.guard").isFile(), "stable lock file survives the dead process");
#endif
    TransferQueue afterKill(crashRoot);
    const auto jobs=afterKill.jobs();
    std::cout<<"Crash journal restored "<<jobs.size()<<" entries; requests "<<dispatched<<" -> "<<requests<<'\n';
    for (const auto &entry:jobs) std::cout<<entry.name.toStdString()<<": "<<entry.state.toStdString()<<'\n';
    check(jobs.size()==2 && jobs[0].state=="Interrupted" && jobs[1].state=="Queued" &&
          !QFile::exists(afterKill.destination(jobs[0].id)) && requests==dispatched,
          "forced restart restores interrupted and queued jobs without publishing or reconnecting");
    check(jobs.size()==2 && afterKill.addUrl(url("resource.tpack"))==jobs[1].id &&
          afterKill.start(jobs[1].id) && until([&]{ return !afterKill.verifiedPath(jobs[1].id).isEmpty(); }),
          "restored HTTP job is deduplicated and verified after explicit activation");
    return failures?1:0;
}
