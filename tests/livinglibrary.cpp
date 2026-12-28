#include "libraryworkspace.h"
#include "catalogbrowser.h"
#include "personalstore.h"
#include "resourcecatalog.h"
#include "researchnavigation.h"
#include "reviewedresource.h"
#include "transferqueue.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QProcess>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <iostream>

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    if (argc<4) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
    const bool publicSource=argc==5 && QByteArray(argv[4])=="--public-source";
    QTemporaryDir profile;
    if (!profile.isValid()) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
    app.setOrganizationName("Testament test");
    app.setApplicationName("Living Library");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,profile.path());
    const bool reopen=argc==6 && QByteArray(argv[4])=="--reopen";
    const QString base=reopen ? QString::fromLocal8Bit(argv[5]) : profile.path();
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,base);
    const QString modulePath=base+"/library";
    const QString personalPath=base+"/personal.sqlite";
    if (reopen) {
        PersonalStore study;
        if (!study.open(personalPath)) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
        const auto saved=study.research().value(0);
        const auto target=savedResearchTarget(saved.kind,saved.id);
        LibraryWorkspace browser(QString::fromLocal8Bit(argv[3]),modulePath,nullptr);
        bool reader=false;
        QTimer::singleShot(0,&browser,[&] {
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            const auto editors=dialog->findChildren<QPlainTextEdit *>();
            reader=!editors.isEmpty() && editors.first()->toPlainText().contains("Abaddon");
            dialog->reject();
        });
        return target.kind==ResearchKind::Book && browser.openTextModule(target.id) && reader ? 0 : 1;
    }
    QElapsedTimer timer;
    QString error;
    {
        // Every bundled resource catalogue must parse; one invalid entry hides the whole catalogue.
        QDir catalogs(QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteDir());
        catalogs.cdUp();
        QDirIterator files(catalogs.absolutePath(), {"*.json"}, QDir::Files, QDirIterator::Subdirectories);
        int parsed=0;
        while (files.hasNext()) {
            const auto path=files.next();
            const auto bytes=ResourceCatalog::read(path);
            if (!bytes.contains("\"testament-catalog\"")) continue;
            QString problem;
            ResourceCatalog::parse(bytes,problem);
            if (!problem.isEmpty()) std::cerr << "bundled catalogue rejected: " << path.toStdString() << std::endl;
            parsed+=problem.isEmpty();
            if (!problem.isEmpty()) return 1;
        }
        std::cout<<(parsed>0?"PASS ":"FAIL ")<<"every bundled resource catalogue parses ("<<parsed<<")"<<std::endl;
        if (!parsed) return 1;
    }
    auto catalog=ResourceCatalog::parse(ResourceCatalog::read(QString::fromLocal8Bit(argv[1])),error);
    if (!error.isEmpty()) { std::cerr << "catalog parse failed: " << error.toStdString() << std::endl; return 1; }
    const auto rows=catalog.search("World English Bible Glossary");
    if (rows.size()!=1) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
    const auto resource=catalog.resources.at(rows.first());
    int failures=0;
    const auto check=[&](bool pass,const char *text) {
        std::cout<<(pass?"PASS ":"FAIL ")<<text<<std::endl;
        failures+=!pass;
    };
    check(isReviewedGlossary(resource),"discover exact public-domain source and pinned metadata");
    QFile fixture(QString::fromLocal8Bit(argv[2]));
    if (!fixture.open(QIODevice::ReadOnly)) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
    const auto original=fixture.readAll();
    auto mutated=original;
    if (mutated.isEmpty()) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
    mutated[0]='!';
    check(convertReviewedGlossary(mutated,error).isEmpty(),"modified publisher response is rejected");
    QWidget dialogParent;
    bool queueApproved=false;
    QTimer::singleShot(0,&dialogParent,[&] {
        auto *discover=qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!discover) return;
        for (auto *button:discover->findChildren<QPushButton *>()) {
            if (button->text()!="Queue resource" || !button->isEnabled()) continue;
            QTimer::singleShot(0,discover,[] {
                if (auto *confirm=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    if (auto *yes=confirm->button(QMessageBox::Yes)) yes->click();
            });
            button->click();
            return;
        }
        discover->reject();
    });
    showResourceCatalogs(&dialogParent,QString::fromLocal8Bit(argv[1]),{},
        [&](const QUrl &url,const QString &digest,qint64 size) {
            queueApproved=url==resource.download && digest==resource.sha256 && size==resource.bytes;
        });
    check(queueApproved,"Discover dialog submits exact catalog identity and size after confirmation");
    QTcpServer server;
    int requests=0;
    if (!publicSource) {
        if (!server.listen(QHostAddress::LocalHost)) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
        QObject::connect(&server,&QTcpServer::newConnection,&app,[&] {
            auto *peer=server.nextPendingConnection();
            QObject::connect(peer,&QTcpSocket::readyRead,peer,[&,peer] {
                if (!peer->canReadLine() || peer->property("sent").toBool()) return;
                peer->readAll();
                peer->setProperty("sent",true);
                ++requests;
                peer->write("HTTP/1.1 200 OK\r\nContent-Length: "+QByteArray::number(original.size())+
                            "\r\nConnection: close\r\n\r\n"+original);
                peer->disconnectFromHost();
            });
        });
    }
    const auto endpoint=publicSource ? resource.download : QUrl(QString("http://127.0.0.1:%1/GLO01.htm").arg(server.serverPort()));
    {
        TransferQueue queue(profile.filePath("staging"));
        const auto job=queue.addUrl(endpoint,resource.sha256,false,resource.bytes);
        app.processEvents();
        check(!job.isEmpty() && queue.activeCount()==0 && requests==0,"queue submission waits for explicit Start");
        if (job.isEmpty()) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
        timer.start();
        if (!queue.start(job)) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
        while (queue.activeCount() && timer.elapsed()<20000) {
            app.processEvents(QEventLoop::AllEvents,10);
            QThread::msleep(2);
        }
        const auto row=queue.jobs().first();
        std::cout<<"MEASURE publisher download "<<timer.elapsed()<<" ms, "<<row.received<<" bytes; "
                 <<row.state.toStdString()<<" "<<row.error.toStdString()<<std::endl;
        const auto staged=queue.verifiedPath(job);
        check(!staged.isEmpty() && row.digest==resource.sha256 && row.received==resource.bytes,"shared download stage matches reviewed SHA-256 and size");
        if (staged.isEmpty()) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
        LibraryWorkspace library(QString::fromLocal8Bit(argv[3]),modulePath,nullptr);
        ModuleStore registry(modulePath);
        auto answer=[&](QMessageBox::StandardButton choice) {
            QTimer::singleShot(0,&library,[choice] {
                if (auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    if (auto *button=box->button(choice)) button->click();
            });
        };
        answer(QMessageBox::No);
        check(!library.importReviewedGlossary(staged) && registry.installed().isEmpty(),
              "declining license and installation review leaves the registry unchanged");
        answer(QMessageBox::Yes);
        timer.restart();
        check(library.importReviewedGlossary(staged) && registry.installed().size()==1,
              "explicit approval installs validated publisher text");
        const auto installed=registry.installed().value(0);
        std::cout<<"MEASURE glossary install "<<timer.elapsed()<<" ms; "<<installed.size<<" native bytes; sha256 "
                 <<installed.digest.toStdString()<<std::endl;
        PersonalStore study;
        if (!study.open(personalPath) || !study.createCollection("Glossary references")) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
        bool saved=false, searched=false, layouts=false;
        library.saveTextReference=[&](const LocalModule &entry) {
            saved=study.saveResearch(study.collections().first().first,
                {"Library text",entry.id,entry.name,entry.source+" • "+entry.license});
        };
        QTimer::singleShot(0,&library,[&] {
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            const auto editors=dialog->findChildren<QPlainTextEdit *>();
            if (!editors.isEmpty()) {
                layouts=true;
                const auto compact=dialog->size();
                for (const auto &screen:{QSize(800,600),QSize(1024,768),QSize(1280,720),QSize(1440,900),QSize(1920,1080)}) {
                    dialog->resize(compact.boundedTo(screen-QSize(30,50)));
                    app.processEvents();
                    layouts &= editors.first()->viewport()->width()>=480 && editors.first()->viewport()->height()>=150 &&
                        dialog->width()<=screen.width() && dialog->height()<=screen.height();
                }
                auto *search=dialog->findChild<QLineEdit *>();
                search->setText("Ezekiel 43:13");
                for (auto *button:dialog->findChildren<QPushButton *>())
                    if (button->text()=="Find next") button->click();
                searched=editors.first()->textCursor().selectedText()=="Ezekiel 43:13";
                for (auto *button:dialog->findChildren<QPushButton *>())
                    if (button->text()=="Save to Study") button->click();
            }
            dialog->reject();
        });
        timer.restart();
        check(library.openTextModule(resource.id) && searched && saved,"native plaintext reader, literal content search and Study reference");
        check(layouts,"reader controls and text fit all five offscreen sizes");
        std::cout<<"MEASURE glossary open/search/read reference "<<timer.elapsed()<<" ms"<<std::endl;
    }
    server.close();
    {
        PersonalStore study;
        if (!study.open(personalPath)) { std::cerr << "early exit at line " << __LINE__ << std::endl; return 1; }
        const auto reference=study.research().value(0);
        const auto target=savedResearchTarget(reference.kind,reference.id);
        LibraryWorkspace reopened(QString::fromLocal8Bit(argv[3]),modulePath,nullptr);
        bool readerFound=false;
        QTimer::singleShot(0,&reopened,[&] {
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            const auto editors=dialog->findChildren<QPlainTextEdit *>();
            readerFound=!editors.isEmpty() && editors.first()->toPlainText().contains("Abaddon");
            dialog->reject();
        });
        check(target.kind==ResearchKind::Book && target.id==resource.id && reopened.openTextModule(target.id) && readerFound,
              "fresh stores reopen the persistent Study resource offline");
    }
    QProcess restarted;
    restarted.start(QCoreApplication::applicationFilePath(),
        {QString::fromLocal8Bit(argv[1]),QString::fromLocal8Bit(argv[2]),QString::fromLocal8Bit(argv[3]),"--reopen",profile.path()});
    const bool completed=restarted.waitForFinished(10000);
    if (!completed) { restarted.kill(); restarted.waitForFinished(1000); }
    check(completed && restarted.exitStatus()==QProcess::NormalExit && restarted.exitCode()==0,
          "a fresh process reopens the saved Study resource with no network fixture");
    return failures!=0;
}
