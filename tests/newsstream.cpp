#include "transferqueue.h"
#include "nzbimport.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>

namespace {
constexpr qint64 large=32*1024*1024;
constexpr qint64 bigger=128*1024*1024;

qint64 residentKiB() {
    QFile status("/proc/self/status");
    if (!status.open(QIODevice::ReadOnly)) return -1;
    for (auto bytes=status.readLine();!bytes.isEmpty();bytes=status.readLine()) {
        const auto line=bytes.simplified().split(' ');
        if (line.value(0)=="VmRSS:") return line.value(1).toLongLong();
    }
    return -1;
}

class Peer : public QTcpServer {
public:
    QSslCertificate cert;
    QSslKey key;
    int requests=0;
    bool interrupt=false, missingPart=false, missingFirst=false;
    QByteArray commands;
private:
    void incomingConnection(qintptr fd) override {
        auto *socket=new QSslSocket(this);
        if (!socket->setSocketDescriptor(fd)) { delete socket; return; }
        socket->setLocalCertificate(cert);
        socket->setPrivateKey(key);
        auto *timer=new QTimer(socket);
        timer->setInterval(1);
        connect(socket,&QSslSocket::encrypted,socket,[socket] { socket->write("201 Loopback\r\n"); });
        connect(socket,&QSslSocket::disconnected,timer,&QTimer::stop);
        connect(socket,&QSslSocket::disconnected,socket,&QObject::deleteLater);
        connect(socket,&QSslSocket::readyRead,socket,[this,socket,timer] {
            while (socket->canReadLine()) {
                const auto command=socket->readLine();
                commands+=command;
                if (command=="MODE READER\r\n") socket->write("200 reader\r\n");
                else if (command=="AUTHINFO USER operator\r\n") socket->write("381 Continue\r\n");
                else if (command=="AUTHINFO PASS local-secret\r\n") socket->write("281 Accepted\r\n");
                else if (command=="CAPABILITIES\r\n") socket->write("101 Caps\r\nVERSION 2\r\n.\r\n");
                else if (command.startsWith("ARTICLE ")) {
                    ++requests;
                    const auto id=command.mid(8).trimmed();
                    if (id=="<missing@test>" || (missingPart && id=="<p2@test>") || (missingFirst && id=="<p1@test>")) { socket->write("430 Missing\r\n"); continue; }
                    socket->write("220 0 ");
                    QTimer::singleShot(5,socket,[this,socket,timer,id] {
                        socket->write(id+" follows\r\nSubject: fixture\r\n");
                        if (id=="<p1@test>" || id=="<p2@test>" || id=="<overlap@test>" ||
                            id=="<wrong-crc@test>" || id=="<wrong-part@test>") {
                            const bool first=id=="<p1@test>";
                            QByteArray encoded;
                            for (const char ch:QByteArray(first?"abc":"def")) encoded+=char(ch+42);
                            const auto number=first ? QByteArray("1") : QByteArray("2");
                            const auto firstByte=first ? QByteArray("1") : id=="<overlap@test>" ? QByteArray("3") : QByteArray("4");
                            const auto lastByte=first ? QByteArray("3") : id=="<overlap@test>" ? QByteArray("5") : QByteArray("6");
                            socket->write("\r\n=ybegin size=6 line=128 part="+number+" name=joined file.txt\r\n"+
                                "=ypart end="+lastByte+" begin="+firstByte+"\r\n"+encoded+
                                "\r\n=yend size=3 part="+number+" pcrc32="+
                                (first?"352441c2":id=="<wrong-part@test>"?"0cc4e160":"0cc4e161")+
                                (first?"":id=="<wrong-crc@test>"?" crc32=4b8e39ee":" crc32=4b8e39ef")+"\r\n.\r\n");
                            return;
                        }
                        if (id=="<yenc@test>") {
                            socket->write("\r\n=ybegin line=128 size=4 name=dot.bin\r\n.....\r\n=yend size=4\r\n.\r\n");
                            return;
                        }
                        const bool multipart=id=="<bigger@test>";
                        if (multipart) socket->write("Content-Type: multipart/mixed; boundary=large-boundary\r\n\r\n"
                            "--large-boundary\r\nContent-Disposition: attachment; filename=first.txt\r\n"
                            "Content-Transfer-Encoding: base64\r\n\r\nQQ==\r\n--large-boundary\r\n");
                        socket->write("Content-Disposition: attachment; filename=large.bin\r\n"
                                      "Content-Transfer-Encoding: base64\r\n\r\n");
                        if (id=="<bad@test>") { socket->write("YWJ\r\n.\r\n"); return; }
                        const bool cut=interrupt;
                        connect(timer,&QTimer::timeout,socket,[socket,timer,cut,multipart,remaining=id=="<small@test>" ? qint64(4*1024*1024) : id=="<bigger@test>" ? bigger : large]() mutable {
                            if (socket->bytesToWrite()+socket->encryptedBytesToWrite()>64*1024) return;
                            if (cut && remaining<large-256*1024) {
                                timer->stop();
                                socket->abort();
                                return;
                            }
                            static const auto row=QByteArray(57,'X').toBase64()+"\r\n";
                            static const auto batch=row.repeated(800);
                            while (remaining>0 && socket->bytesToWrite()+socket->encryptedBytesToWrite()<64*1024) {
                                if (remaining>=57*800) {
                                    socket->write(batch);
                                    remaining-=57*800;
                                } else {
                                    const auto size=qMin<qint64>(57,remaining);
                                    socket->write(QByteArray(size,'X').toBase64()+"\r\n");
                                    remaining-=size;
                                }
                            }
                            if (!remaining) {
                                socket->write(multipart?"--large-boundary--\r\n.\r\n":".\r\n");
                                timer->stop();
                            }
                        });
                        timer->start();
                    });
                }
            }
        });
        socket->startServerEncryption();
    }
};
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if (argc!=3) return 1;
    QTemporaryDir temp;
    if (!temp.isValid()) return 1;
    Peer peer;
    QFile crt(QString::fromLocal8Bit(argv[1])), key(QString::fromLocal8Bit(argv[2]));
    if (!crt.open(QIODevice::ReadOnly) || !key.open(QIODevice::ReadOnly)) return 1;
    peer.cert=QSslCertificate(crt.readAll());
    peer.key=QSslKey(key.readAll(),QSsl::Rsa);
    if (!peer.listen(QHostAddress::LocalHost)) return 1;
    const auto root=temp.filePath("staging");
    int failed=0;
    auto check=[&](bool ok,const char *label) {
        std::cout<<(ok?"PASS ":"FAIL ")<<label<<std::endl;
        failed+=!ok;
    };
    qint64 peak=0;
    auto until=[&](auto predicate) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed()<12000) {
            app.processEvents(QEventLoop::AllEvents,5);
            peak=qMax(peak,residentKiB());
            if (predicate()) return true;
            QThread::msleep(1);
        }
        return false;
    };
    const auto add=[&](TransferQueue &queue,const QString &id) {
        return queue.addNewsArticle("127.0.0.1",peer.serverPort(),"test.files",id,"Synthetic");
    };
    QString saved;
    {
        TransferQueue queue(root);
        saved=add(queue,"<large@test>");
        check(!saved.isEmpty() && peer.requests==0,"explicit queue creation makes no connection");
        check(add(queue,"<bad@test>\r\nPOST").isEmpty(),"invalid Message-ID rejected");
        check(queue.start(saved) && until([&]{return queue.jobs().first().error.contains("certificate");}) &&
              peer.commands.isEmpty(),"certificate rejection precedes authentication and retrieval");
    }
    auto config=QSslConfiguration::defaultConfiguration();
    config.addCaCertificate(peer.cert);
    QSslConfiguration::setDefaultConfiguration(config);
    {
        TransferQueue queue(root);
        auto only=[&](const QString &state) { return queue.jobs().first().state==state; };
        check(peer.requests==0 && queue.isNewsStream(saved),"restart restores endpoint and ID without automatic retrieval");
        queue.setNewsLogin(saved,"operator","local-secret");
        QFile journal(root+"/queue.json");
        check(journal.open(QIODevice::ReadOnly) && !journal.readAll().contains("local-secret"),"login is session-only");
        peer.interrupt=true;
        check(queue.start(saved) && until([&]{return only("Interrupted");}) &&
              !QFile::exists(queue.destination(saved)),"interrupted payload never publishes");
    }
    auto activeQueue=std::make_unique<TransferQueue>(root);
    auto &queue=*activeQueue;
    auto state=[&](const QString &id) {
        for (const auto &job:queue.jobs()) if (job.id==id) return job;
        return TransferJob{};
    };
    peer.interrupt=false;
    check(queue.start(saved) && until([&]{return state(saved).received>=256*1024;}),"verified transfer reports live byte progress");
    queue.cancel(saved);
    check(state(saved).state=="Cancelled" && !QFile::exists(queue.destination(saved)),"cancellation discards unpublished data");
    const auto residentBefore=residentKiB();
    peak=residentBefore;
    QElapsedTimer elapsed;
    elapsed.start();
    check(queue.start(saved) && until([&]{return state(saved).state=="Completed";}),"large single-part attachment completes on explicit retry");
    const auto ms=elapsed.elapsed();
    std::cout<<"MEASURE "<<large<<" decoded bytes in "<<ms<<" ms; RSS start "<<residentBefore
             <<" KiB, sampled peak "<<peak<<" KiB, delta "<<peak-residentBefore<<" KiB"<<std::endl;
    check(residentBefore>0 && peak-residentBefore<16*1024,"32 MiB streamed payload with sampled RSS growth under 16 MiB");
    QFile output(queue.destination(saved));
    bool bytesOk=output.open(QIODevice::ReadOnly) && output.size()==large;
    while (bytesOk && !output.atEnd()) {
        const auto block=output.read(65536);
        bytesOk=!block.isEmpty() && block==QByteArray(block.size(),'X');
    }
    check(bytesOk && !state(saved).imported && state(saved).digest.size()==64,"exact staged data, SHA-256 and separate import");
    const auto small=add(queue,"<small@test>");
    const auto smallBefore=residentKiB();
    peak=smallBefore;
    elapsed.restart();
    check(queue.start(small) && until([&]{return state(small).state=="Completed";}) &&
          state(small).received==4*1024*1024,"4 MiB comparison transfer");
    std::cout<<"MEASURE 4194304 decoded bytes in "<<elapsed.elapsed()<<" ms; RSS start "<<smallBefore
             <<" KiB, sampled peak "<<peak<<" KiB, delta "<<peak-smallBefore<<" KiB"<<std::endl;
    const auto big=queue.addNewsArticle("127.0.0.1",peer.serverPort(),"test.files","<bigger@test>","Synthetic multipart",1);
    const auto bigBefore=residentKiB();
    peak=bigBefore;
    elapsed.restart();
    check(queue.start(big) && until([&]{return state(big).state=="Completed";}) &&
          state(big).received==bigger,"128 MiB selected multipart attachment transfer");
    std::cout<<"MEASURE "<<bigger<<" decoded bytes in "<<elapsed.elapsed()<<" ms; RSS start "<<bigBefore
             <<" KiB, sampled peak "<<peak<<" KiB, delta "<<peak-bigBefore<<" KiB"<<std::endl;
    elapsed.restart();
    check(!queue.verifiedPath(big,[&](qint64,qint64) { peak=qMax(peak,residentKiB()); return true; }).isEmpty(),
          "streaming verification above 32 MiB");
    std::cout<<"MEASURE 128 MiB SHA-256 recheck "<<elapsed.elapsed()<<" ms; sampled RSS "<<peak<<" KiB"<<std::endl;
    check(queue.verifiedPath(big,[](qint64 done,qint64) { return done<4*1024*1024; }).isEmpty(),
          "large file validation cancellation");
    const auto changedPath=queue.destination(big);
    check(queue.verifiedPath(big,[&](qint64 done,qint64) {
        if (!done) {
            QFile change(changedPath);
            if (change.open(QIODevice::ReadWrite)) { change.write("!"); change.flush(); }
        }
        return true;
    }).isEmpty(),"mutated staged file is rejected during verification");
    const auto yenc=add(queue,"<yenc@test>");
    check(queue.start(yenc) && until([&]{return state(yenc).state=="Completed";}),"streamed yEnc and NNTP leading-dot unstuffing");
    QFile dots(queue.verifiedPath(yenc));
    check(dots.open(QIODevice::ReadOnly) && dots.readAll()==QByteArray(4,'\x04'),"decoded dot-stuffed payload is exact");
    for (const auto &article:QStringList{"<bad@test>","<missing@test>"}) {
        const auto id=add(queue,article);
        check(queue.start(id) && until([&]{return state(id).state=="Failed";}) &&
              !QFile::exists(queue.destination(id)),"malformed or unavailable article cannot publish a file");
    }
    const auto addParts=[&](TransferQueue &target,const QString &second) {
        return target.addNewsMultipart("127.0.0.1",peer.serverPort(),"test.files","Multipart",{"<p1@test>",second});
    };
    check(addParts(queue,"<p1@test>").isEmpty(),"duplicate segment Message-IDs rejected");
    peer.missingPart=true;
    const auto multipart=addParts(queue,"<p2@test>");
    check(queue.start(multipart) && until([&]{return state(multipart).state=="Failed";}) &&
          queue.hasPartial(multipart) && state(multipart).error.contains("missing",Qt::CaseInsensitive) &&
          !QFileInfo::exists(queue.destination(multipart)),"missing segment preserves verified prefix without publishing");
    const auto previouslyFetched=peer.commands.count("ARTICLE <p1@test>");
    activeQueue.reset();
    activeQueue=std::make_unique<TransferQueue>(root);
    auto &recoveredQueue=*activeQueue;
    const auto currentState=[&](const QString &id) {
        for (const auto &job:recoveredQueue.jobs()) if (job.id==id) return job;
        return TransferJob{};
    };
    peer.missingPart=false;
    check(recoveredQueue.hasPartial(multipart) && recoveredQueue.start(multipart) &&
          until([&]{return currentState(multipart).state=="Completed";}) &&
          peer.commands.count("ARTICLE <p1@test>")==previouslyFetched,"restart retrieves only the missing segment");
    QFile joined(recoveredQueue.verifiedPath(multipart));
    check(joined.open(QIODevice::ReadOnly) && joined.readAll()=="abcdef","multipart publishes only verified assembled bytes");
    for (const auto &second:QStringList{"<overlap@test>","<wrong-crc@test>","<wrong-part@test>"}) {
        const auto id=addParts(recoveredQueue,second);
        check(recoveredQueue.start(id) && until([&]{return currentState(id).state=="Failed";}) &&
              !QFileInfo::exists(recoveredQueue.destination(id)),"bad ranges or checksums prevent multipart publication");
    }
    peer.missingFirst=true;
    const auto outOfOrder=addParts(recoveredQueue,"<p2@test>");
    check(recoveredQueue.start(outOfOrder) && until([&]{return currentState(outOfOrder).state=="Failed";}) &&
          recoveredQueue.hasPartial(outOfOrder),"second segment can finish while the first is unavailable");
    const auto secondCount=peer.commands.count("ARTICLE <p2@test>");
    peer.missingFirst=false;
    check(recoveredQueue.start(outOfOrder) && until([&]{return currentState(outOfOrder).state=="Completed";}) &&
          peer.commands.count("ARTICLE <p2@test>")==secondCount,"out-of-order parts assemble without fetching verified bytes again");
    const auto pause=addParts(recoveredQueue,"<p2@test>");
    auto interruption=QObject::connect(&recoveredQueue,&TransferQueue::changed,&app,[&] {
        const auto job=currentState(pause);
        if (job.note.contains("assembling") && job.received>0 && recoveredQueue.canPause(pause))
            recoveredQueue.pause(pause);
    });
    check(recoveredQueue.start(pause) && until([&]{return currentState(pause).state=="Paused";}) &&
          recoveredQueue.hasPartial(pause) && !QFileInfo::exists(recoveredQueue.destination(pause)),
          "paused assembly preserves segments and does not publish");
    QObject::disconnect(interruption);
    const auto beforeAssembly=peer.requests;
    check(recoveredQueue.start(pause) && until([&]{return currentState(pause).state=="Completed";}) &&
          peer.requests==beforeAssembly,"explicit assembly retry needs no network when all parts are verified");
    const QByteArray mime=
        "Content-Type: multipart/mixed;\n boundary=\"outer\"\n\n--outer\n"
        "Content-Type: multipart/alternative; boundary=inner\n\n--inner\nContent-Type: text/plain\n\npreview\n--inner--\n"
        "--outer\nContent-Disposition: attachment; filename*=UTF-8''first%20file.txt\nContent-Transfer-Encoding: base64\n\nSGVsbG8=\n"
        "--outer\nContent-Disposition: attachment; filename=second.txt\nContent-Transfer-Encoding: quoted-printable\n\nA=20B=\nC\n--outer--";
    QStringList attachments;
    const auto firstMime=decodeNewsAttachment(mime,0,&attachments);
    check(firstMime.bytes=="Hello" && attachments==QStringList{"first file.txt","second.txt"} &&
          decodeNewsAttachment(mime,1).bytes=="A BC","multipart nesting, folded boundaries, filename* and selected quoted-printable");
    check(!decodeNewsAttachment(QByteArray(mime).replace("--outer--","--wrong--")).isValid() &&
          !decodeNewsAttachment(QByteArray(mime).replace("first%20file.txt","%2e%2e%2funsafe")).isValid(),
          "malformed boundary and encoded path traversal rejected");
    QByteArray tooDeep;
    for (int i=0;i<9;++i) {
        const auto boundary="part"+QByteArray::number(i);
        tooDeep+="Content-Type: multipart/mixed; boundary="+boundary+"\n\n--"+boundary+"\n";
    }
    check(!decodeNewsAttachment(tooDeep+mime).isValid(),"MIME nesting limit enforced");
    const QByteArray nzb=R"(<nzb xmlns="http://www.newzbin.com/DTD/2003/nzb"><head><meta type="title">Fixture</meta></head>
      <file subject="Multipart fixture"><groups><group>test.files</group></groups><segments>
      <segment number="2" bytes="100">p2@test</segment><segment number="1" bytes="150">p1@test</segment>
      </segments></file><file subject="Single fixture"><groups><group>test.files</group></groups>
      <segments><segment number="1" bytes="50">yenc@test</segment></segments></file></nzb>)";
    QString xmlError;
    const auto files=parseNzb(nzb,xmlError);
    check(files.size()==2 && files.first().advertised==250 &&
          files.first().ids==QStringList{"<p1@test>","<p2@test>"},"NZB parses file choices and orders out-of-order records");
    check(parseNzb(QByteArray(nzb).replace("number=\"2\"","number=\"1\""),xmlError).isEmpty() &&
          parseNzb(QByteArray(nzb).replace("p2@test","p2 bad@test"),xmlError).isEmpty() &&
          parseNzb(QByteArray(1024*1024+1,' '),xmlError).isEmpty() &&
          parseNzb("<!DOCTYPE nzb [<!ENTITY e SYSTEM 'file:///tmp/no-access'>]><nzb>&e;</nzb>",xmlError).isEmpty() &&
          parseNzb("<nzb><file></nzb>",xmlError).isEmpty(),"NZB rejects duplicate numbering, invalid IDs, DTDs and malformed or oversized XML");
    if (files.size()==2) {
        const int before=peer.requests;
        const auto fromNzb=recoveredQueue.addNewsMultipart("127.0.0.1",peer.serverPort(),files.first().groups.first(),
                                                           files.first().subject,files.first().ids);
        check(recoveredQueue.containsNewsPlan("127.0.0.1",peer.serverPort(),files.first().ids) &&
              !recoveredQueue.containsNewsPlan("127.0.0.1",peer.serverPort(),{"<never-queued@test>"}),"NZB detects exact existing plans independently");
        check(!fromNzb.isEmpty() && peer.requests==before && currentState(fromNzb).state=="Queued",
              "NZB job creation never connects before explicit Start");
        check(recoveredQueue.start(fromNzb) && until([&]{return currentState(fromNzb).state=="Completed";}) &&
              !recoveredQueue.verifiedPath(fromNzb).isEmpty(),"validated NZB plan retrieves and stages via the shared queue");
    }
    return failed!=0;
}
