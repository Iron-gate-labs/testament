#include "nntpclient.h"
#include "feedreader.h"
#include "newsworkspace.h"
#include "transferqueue.h"
#include "networkdirectory.h"
#include <QApplication>
#include <QAction>
#include <QAbstractButton>
#include <QMessageBox>
#include <QElapsedTimer>
#include <QFile>
#include <QListWidget>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QSslKey>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QTreeWidget>

template <typename Condition> bool until(Condition condition) {
    QElapsedTimer timer;
    timer.start();
    do {
        QCoreApplication::processEvents();
        if (condition()) return true;
        QThread::msleep(1);
    } while (timer.elapsed()<3000);
    return false;
}

class NewsTlsFixture : public QTcpServer {
public:
    QSslCertificate cert;
    QSslKey key;
    QByteArray received;
    bool conversation=false;
    int posts=0;
    void incomingConnection(qintptr descriptor) override {
        auto *peer = new QSslSocket(this);
        if (!peer->setSocketDescriptor(descriptor)) { delete peer; return; }
        peer->setLocalCertificate(cert);
        peer->setPrivateKey(key);
        if (conversation) QObject::connect(peer,&QSslSocket::encrypted,peer,[peer] { peer->write("200 Posting available\r\n"); });
        QObject::connect(peer,&QSslSocket::readyRead,this,[=] {
            if (!conversation) { received+=peer->readAll(); return; }
            while (peer->canReadLine()) {
                const auto line=peer->readLine();
                received+=line;
                if (line=="MODE READER\r\n") peer->write("500 MODE READER unavailable\r\n");
                else if (line=="AUTHINFO USER tester\r\n") peer->write("381 Password required\r\n");
                else if (line=="AUTHINFO PASS fixture-secret\r\n") peer->write("281 Authorized\r\n");
                else if (line.startsWith("AUTHINFO PASS ")) peer->write("481 Authentication rejected\r\n");
                else if (line=="CAPABILITIES\r\n") peer->write("101 Capabilities\r\nVERSION 2\r\nPOST\r\n.\r\n");
                else if (line=="POST\r\n") peer->write("340 Send it\r\n");
                else if (line==".\r\n") {
                    ++posts;
                    if (posts==1) peer->write("240 Accepted\r\n");
                    else if (posts==2) peer->write("441 Rejected\r\n");
                    else peer->disconnectFromHost();
                }
            }
        });
        peer->startServerEncryption();
    }
};

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    if (argc < 6) return 1;
    QTemporaryDir profile;
    if (!profile.isValid()) return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,profile.path());
    app.setOrganizationName("Testament Tests");
    app.setApplicationName("Usenet");
    QTextStream out(stdout);
    int failures=0;
    const auto check = [&](bool ok,const char *label) { out<<(ok?"PASS ":"FAIL ")<<label<<Qt::endl; failures+=!ok; };

    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost,0)) return 1;
    QByteArray wire;
    int sessions = 0;
    QObject::connect(&server,&QTcpServer::newConnection,&app,[&] {
        auto *peer = server.nextPendingConnection();
        ++sessions;
        peer->write("201 Usenet");
        QTimer::singleShot(10,peer,[=] { peer->write(" read only\r\n"); });
        QObject::connect(peer,&QTcpSocket::readyRead,peer,[&,peer] {
            while (peer->canReadLine()) {
                const auto cmd = peer->readLine();
                wire += cmd;
                if (cmd == "MODE READER\r\n") {
                    peer->write("200 reader mode\r\n");
                } else if (cmd == "CAPABILITIES\r\n") {
                    peer->write("500 legacy fixture\r\n");
                } else if (cmd == "LIST ACTIVE gated.*\r\n") {
                    peer->write("480 login required\r\n");
                } else if ((cmd == "LIST ACTIVE test.*\r\n" || cmd == "LIST ACTIVE test.study\r\n")) {
                    peer->write("215 list follows\r\ntest.study 12 11 y\r\n.\r\n");
                } else if (cmd == "LIST ACTIVE\r\n") {
                    peer->write("215 list follows\r\ntest.study 12 11 y\r\n.\r\n");
                } else if (cmd == "GROUP test.pages\r\n") {
                    peer->write("211 50 1 50 test.pages\r\n");
                } else if (cmd == "OVER 31-50\r\n" || cmd == "OVER 11-30\r\n" ||
                           cmd == "XOVER 31-50\r\n" || cmd == "XOVER 11-30\r\n") {
                    const auto first = cmd.contains("31-50") ? 31 : 11;
                    const auto last = cmd.contains("31-50") ? 50 : 30;
                    QByteArray body = "224 overview\r\n";
                    for (auto number = first; number <= last; ++number) {
                        body += QByteArray::number(number) + "\tPage " + QByteArray::number(number) +
                                "\tAlice\tToday\t<p" + QByteArray::number(number) + "@test>\t\t40\t2\r\n";
                    }
                    peer->write(body + ".\r\n");
                } else if (cmd == "GROUP test.study\r\n") {
                    peer->write("211 2 11 12 test.study\r\n");
                } else if (cmd == "OVER 11-12\r\n") {
                    peer->write("500 unknown command\r\n");
                } else if (cmd == "XOVER 11-12\r\n") {
                    peer->write("224 overview\r\n11\tParent\tAlice\t28 Nov 2026\t<parent@test>\t\t100\t4\r\n"
                                "12\tReply\tBob\t28 Nov 2026\t<reply@test>\t<parent@test>\t60\t3\r\n.\r\n");
                } else if (cmd == "GROUP test.attach\r\n") {
                    peer->write("211 1 22 22 test.attach\r\n");
                } else if (cmd == "OVER 22-22\r\n") {
                    peer->write("224 overview\r\n22\tFile\tAlice\tToday\t<file@test>\t\t100\t4\r\n.\r\n");
                } else if (cmd == "ARTICLE 22\r\n") {
                    peer->write("220 22 <file@test>\r\nContent-Disposition: attachment; filename=example.txt\r\n"
                        "Content-Transfer-Encoding: base64\r\n\r\nSGVsbG8=\r\n.\r\n");
                } else if (cmd == "ARTICLE 12\r\n") {
                    peer->write("220 12 <reply@test>\r\nSubject: Reply\r\n\r\nRead John 3:16\r\n..leading dot\r\n");
                    QTimer::singleShot(10,peer,[=] { peer->write(".\r\n"); });
                }
            }
        });
    });
    QSettings().setValue("fellowship/usenet-directory",
        writeNetworkDirectory({{"Local","127.0.0.1",{},{},{},{},server.serverPort(),false}}));
    ScriptureEngine bible;
    if (!bible.open(QString::fromLocal8Bit(argv[1]))) return 1;
    const auto click = [&](QWidget &workspace,const QString &label) {
        for (auto *button : workspace.findChildren<QPushButton *>())
            if (button->text()==label && button->isEnabled()) { button->click(); return true; }
        return false;
    };
    for (int pass=0; pass<2; ++pass) {
        NewsWorkspace workspace(bible,nullptr);
        auto *groups = workspace.findChild<QListWidget *>();
        auto *threads = workspace.findChild<QTreeWidget *>();
        auto *article = workspace.findChild<QPlainTextEdit *>();
        check(sessions==pass,"Usenet opens without automatic connection");
        check(click(workspace,"Connect") && until([&] { return click(workspace,"List newsgroups"); }) &&
              until([&] { return groups->count()==1; }),"fragmented greeting and explicit group list");
        for (auto *edit : workspace.findChildren<QLineEdit *>())
            if (edit->placeholderText()=="Newsgroup name") edit->setText("test.study");
        const bool listed = click(workspace,"Open group") && until([&] { return threads->topLevelItemCount()==1; });
        auto *root = threads->topLevelItem(0);
        check(listed && root && root->childCount()==1 && wire.contains("XOVER 11-12"),"overview fallback and References thread");
        if (!root || root->childCount()!=1) return 1;
        auto *reply = root->child(0);
        check(reply->font(0).bold()==(pass==0),"read state persists across sessions");
        if (pass==0) {
            threads->setCurrentItem(reply);
            for (auto *action : workspace.findChildren<QAction *>())
                if (action->text() == "Toggle article favorite") action->trigger();
            check(threads->currentItem() && threads->currentItem()->text(0).endsWith("Reply") &&
                  threads->currentItem()->text(0).startsWith("★"),
                  "favoriting a threaded article keeps it selected");
            check(click(workspace,"Read article") && until([&] { return article->toPlainText().contains(".leading dot"); }),
                "article retrieval separates headers and removes dot-stuffing");
            bool opened = false;
            workspace.openPassage = [&](const QString &edition,const ScriptureReference &ref) {
                opened = edition=="engwebp" && ref.book=="JHN" && ref.firstVerse=="16";
            };
            check(click(workspace,"Open Scripture") && opened,"article Scripture preview uses local data");
        }
        check(click(workspace,"Disconnect"),"explicit disconnect");
    }
    {
        NewsWorkspace workspace(bible,nullptr);
        for (auto *edit:workspace.findChildren<QLineEdit *>())
            if (edit->placeholderText()=="Newsgroup name") edit->setText("test.study");
        auto *threads=workspace.findChild<QTreeWidget *>();
        check(click(workspace,"Open group") && threads->topLevelItemCount()==1,"cached group opens offline");
        if (auto *root=threads->topLevelItem(0)) threads->setCurrentItem(root->child(0));
        check(click(workspace,"Read article") && workspace.findChild<QPlainTextEdit *>()->toPlainText().contains("John 3:16") &&
              sessions==2,"offline body cache requires no network connection");
    }
    {
        TransferQueue queue(profile.filePath("attachments"));
        NewsWorkspace workspace(bible,nullptr);
        workspace.queueAttachment=[&](const QString &source,const NewsAttachment &attachment) {
            return !queue.addNewsAttachment(attachment.filename,source,attachment.integrity,attachment.bytes).isEmpty();
        };
        for (auto *edit:workspace.findChildren<QLineEdit *>())
            if (edit->placeholderText()=="Newsgroup name") edit->setText("test.attach");
        auto *threads=workspace.findChild<QTreeWidget *>();
        check(click(workspace,"Connect") && until([&] { return click(workspace,"Open group"); }) &&
              until([&]{return threads->topLevelItemCount()==1;}),"explicit attachment group overview");
        threads->setCurrentItem(threads->topLevelItem(0));
        check(click(workspace,"Read article") && until([&] {
            return workspace.findChild<QPlainTextEdit *>()->toPlainText().contains("possible attachment");
        }) && queue.jobs().isEmpty(),"reading an attachment article does not queue or stage it");
        const auto review=[&] {
            for (auto *action:workspace.findChildren<QAction *>())
                if (action->text()=="Review article attachment…" && action->isEnabled()) { action->trigger(); return true; }
            return false;
        };
        QTimer::singleShot(0,&workspace,[&] {
            if (auto *confirm=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                confirm->button(QMessageBox::No)->click();
        });
        check(review() && queue.jobs().isEmpty(),"declining attachment review stages nothing");
        QTimer::singleShot(0,&workspace,[&] {
            if (auto *confirm=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                confirm->button(QMessageBox::Yes)->click();
        });
        check(review() && queue.jobs().size()==1 && queue.jobs().first().state=="Queued" &&
              queue.jobs().first().source.contains("<file@test>") &&
              !QFile::exists(queue.destination(queue.jobs().first().id)),"attachment queue requires explicit approval and Start");
        if (queue.jobs().isEmpty()) return 1;
        const auto id=queue.jobs().first().id;
        check(queue.start(id) && until([&]{return queue.jobs().first().state=="Completed";}),"NNTP attachment uses shared staging");
        QFile staged(queue.verifiedPath(id));
        check(staged.open(QIODevice::ReadOnly) && staged.readAll()=="Hello" && !queue.jobs().first().imported,
              "NNTP staging verifies exact bytes with separate import");
        const auto cancel=queue.addNewsAttachment("large.txt","loopback","fixture",QByteArray(300000,'x'));
        QObject::connect(&queue,&TransferQueue::changed,&workspace,[&] {
            const auto job=queue.jobs().last();
            if (job.id==cancel && job.state=="Transferring") queue.cancel(cancel);
        });
        check(queue.start(cancel) && until([&]{return queue.jobs().last().state=="Cancelled";}) &&
              !QFile::exists(queue.destination(cancel)),"cancelling NNTP staging leaves no completed file");
    }
    const QByteArray mime="Content-Disposition: attachment; filename=example.txt\nContent-Transfer-Encoding: base64\n\nSGVsbG8=";
    check(decodeNewsAttachment(mime).bytes=="Hello" &&
          !decodeNewsAttachment(QByteArray(mime).replace("SGVsbG8=","SG!!")).isValid() &&
          !decodeNewsAttachment(QByteArray(mime).replace("example.txt","../outside")).isValid(),
          "strict MIME Base64 and unsafe filename checks");
    QByteArray yenc("Subject: Test\n\n=ybegin line=128 size=5 name=sample.txt\n");
    for (const char ch:QByteArray("Hello")) yenc+=char(ch+42);
    yenc+="\n=yend size=5 crc32=f7d18982";
    check(decodeNewsAttachment(yenc).bytes=="Hello" &&
          !decodeNewsAttachment(QByteArray(yenc).replace("f7d18982","f7d18980")).isValid() &&
          !decodeNewsAttachment(QByteArray(yenc).replace("yend size=5","yend size=6")).isValid() &&
          !decodeNewsAttachment(QByteArray(yenc).replace("ybegin line","ybegin part=1 line")).isValid(),
          "single-part yEnc requires matching size and optional CRC32 and refuses multipart");
    NntpClient discovery;
    QStringList discovered;
    QString discoveryStatus;
    QObject::connect(&discovery,&NntpClient::groups,&app,[&](const QStringList &groups) { discovered = groups; });
    QObject::connect(&discovery,&NntpClient::status,&app,[&](const QString &text,bool) { discoveryStatus = text; });
    check(discovery.start("127.0.0.1",server.serverPort(),false) && until([&]{ return discovery.isIdle(); }) &&
          !discovery.listGroups("test.*\r\nPOST") && discovery.listGroups("test.*") &&
          until([&]{ return discovered.contains("test.study"); }), "scoped LIST ACTIVE refuses multiline input");
    check(discovery.listGroups("gated.*") &&
          until([&]{ return discovery.isIdle() && discoveryStatus.contains("requires a TLS login"); }) &&
          !wire.contains("AUTHINFO"), "restricted group listing explains authentication and leaves the session idle");
    discovery.stop();
    {
        NewsWorkspace workspace(bible, nullptr);
        auto *pageSize = workspace.findChild<QSpinBox *>();
        auto *threads = workspace.findChild<QTreeWidget *>();
        check(pageSize && pageSize->accessibleName() == "Usenet overview page size", "overview page size is configurable");
        if (pageSize) pageSize->setValue(20);
        for (auto *edit : workspace.findChildren<QLineEdit *>())
            if (edit->placeholderText() == "Newsgroup name") edit->setText("test.pages");
        check(click(workspace, "Connect") && until([&] { return click(workspace, "Open group"); }) &&
              until([&] { return threads->topLevelItemCount() == 20; }) &&
              wire.contains("OVER 31-50"),
              "large group loads only the newest overview page");
        check(click(workspace, "Older articles") &&
              until([&] { return threads->topLevelItemCount() == 40; }) &&
              wire.contains("OVER 11-30"),
              "older overview page merges without loading the whole group");
        check(click(workspace, "Disconnect"), "paging fixture disconnects");
    }
    NntpClient insecure;
    check(!insecure.start("127.0.0.1",119,false,"tester","fixture-secret") &&
          !insecure.start("127.0.0.1",563,true,"tester\r\nPOST","fixture-secret"),
          "plaintext login and authentication command injection refused");
    check(!insecure.start("example.invalid",119,false),"remote cleartext Usenet rejected");

    NewsTlsFixture tls;
    QFile cert(QString::fromLocal8Bit(argv[2])), key(QString::fromLocal8Bit(argv[3]));
    if (!cert.open(QIODevice::ReadOnly) || !key.open(QIODevice::ReadOnly)) return 1;
    tls.cert=QSslCertificate(cert.readAll());
    tls.key=QSslKey(key.readAll(),QSsl::Rsa);
    NntpClient secured;
    QString securityStatus;
    QObject::connect(&secured,&NntpClient::status,&app,[&](const QString &status,bool) { securityStatus=status; });
    check(tls.listen(QHostAddress::LocalHost,0) && secured.start("127.0.0.1",tls.serverPort(),true) &&
          until([&] { return securityStatus.contains("TLS certificate"); }) && tls.received.isEmpty(),
          "untrusted Usenet TLS fails without a plaintext fallback");
    FeedReader secureFeed;
    QString feedError;
    QObject::connect(&secureFeed,&FeedReader::finished,&app,[&](const QList<FeedArticle> &,const QString &error) {
        feedError=error;
    });
    check(secureFeed.refresh(QUrl(QString("https://127.0.0.1:%1/fail").arg(tls.serverPort()))) &&
          until([&] { return !feedError.isEmpty(); }) && tls.received.isEmpty(),
          "feed TLS verification failure sends no HTTP request");
    NewsTlsFixture trusted;
    QFile trustedCert(QString::fromLocal8Bit(argv[4])), trustedKey(QString::fromLocal8Bit(argv[5]));
    if (!trustedCert.open(QIODevice::ReadOnly) || !trustedKey.open(QIODevice::ReadOnly)) return 1;
    trusted.cert=QSslCertificate(trustedCert.readAll());
    trusted.key=QSslKey(trustedKey.readAll(),QSsl::Rsa);
    trusted.conversation=true;
    auto ssl=QSslConfiguration::defaultConfiguration();
    ssl.addCaCertificate(trusted.cert);
    QSslConfiguration::setDefaultConfiguration(ssl);
    NntpClient posting;
    int results=0;
    bool accepted=false;
    QString postingStatus;
    QObject::connect(&posting,&NntpClient::status,&app,[&](const QString &status,bool) { postingStatus=status; });
    QObject::connect(&posting,&NntpClient::postResult,&app,[&](bool ok) { accepted=ok; ++results; });
    check(trusted.listen(QHostAddress::LocalHost) &&
          posting.start("127.0.0.1",trusted.serverPort(),true,"tester","fixture-secret") &&
          until([&]{return posting.canPost();}) && trusted.received.contains("AUTHINFO PASS fixture-secret") &&
          !postingStatus.contains("fixture-secret"),"verified TLS authentication and POST capability discovery");
    check(!posting.post("test.study,test.other","test@example.org","Title","body") &&
          !posting.post("test.study","test@example.org","Title\r\nX: injected","body") &&
          !trusted.received.contains("POST\r\n"),"posting rejects crosspost and header injection");
    const auto submit=[&] { return posting.post("test.study","test@example.org","Title","body\n.leading","<id@test>"); };
    check(submit() && until([&]{return results==1;}) && accepted && trusted.received.contains("\r\n..leading\r\n") &&
          trusted.received.contains("References: <id@test>"),"explicit loopback posting, references and dot-stuffing");
    check(submit() && until([&]{return results==2;}) && !accepted && postingStatus.contains("rejected"),"posting rejection reported");
    check(submit() && until([&]{return results==3;}) && !accepted && postingStatus.contains("uncertain") &&
          trusted.posts==3,"interrupted delivery reported as uncertain without retry");
    NntpClient rejected;
    QString rejectedStatus;
    QObject::connect(&rejected, &NntpClient::status, &app, [&](const QString &message, bool) {
        rejectedStatus = message;
    });
    check(rejected.start("127.0.0.1", trusted.serverPort(), true, "tester", "fixture-incorrect") &&
          until([&]{ return rejectedStatus.contains("authentication rejected"); }) &&
          !rejected.canPost() && !rejectedStatus.contains("fixture-incorrect"),
          "verified TLS with rejected NNTP password reports failure without exposing the secret");
    return failures ? 1 : 0;
}
