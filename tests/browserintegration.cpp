#include "browserdownloads.h"
#include <cstdlib>
#include "mainwindow.h"
#include <QApplication>
#include <QDirIterator>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QInputDialog>
#include <QKeyEvent>
#include <QPushButton>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QWebEnginePage>
#include <QWebEnginePermission>
#include <QWebEngineProfile>
#include <QWebEngineView>
#include <QtWebEngineCore/qtwebenginecoreglobal.h>
#include <iostream>
#include <unistd.h>
#include <csignal>

namespace {
void need(bool value, const char *label) {
    std::cout<<(value?"PASS ":"FAIL ")<<label<<std::endl;
    if (!value) std::exit(1);
}
template<class F> bool waitFor(F predicate, int timeout=9000) {
    QElapsedTimer clock; clock.start();
    do {
        QCoreApplication::processEvents();
        if (predicate()) return true;
        QThread::msleep(8);
    } while (clock.elapsed()<timeout);
    return false;
}
QByteArray read(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
}
QByteArray link(const QString &path) {
    char buffer[128];
    const auto n=readlink(QFile::encodeName(path).constData(), buffer, sizeof buffer);
    return n>0?QByteArray(buffer,n):QByteArray{};
}
qint64 value(QByteArray status, QByteArray key) {
    for (auto line:status.split('\n')) if (line.startsWith(key)) return line.sliced(key.size()).simplified().split(' ').first().toLongLong();
    return 0;
}
struct Counts { int helpers=0, renderers=0, sandboxed=0; };
Counts snapshot(const char *name) {
    Counts c;
    qint64 totalRss=0,totalPss=0; int pssSamples=0;
    const auto self=QString("/proc/%1").arg(getpid());
    const auto selfStatus=read(self+"/status");
    QDir proc("/proc");
    for (const auto &dir:proc.entryList(QDir::Dirs|QDir::NoDotAndDotDot)) {
        bool valid;
        const auto pid=dir.toInt(&valid);
        if (!valid) continue;
        const auto root="/proc/"+dir;
        const auto cmd=read(root+"/cmdline").split('\0');
        const bool helper=cmd.first().contains("QtWebEngineProcess");
        if (!helper && pid!=getpid()) continue;
        const auto status=read(root+"/status");
        totalRss+=value(status,"VmRSS:");
        const auto pss=read(root+"/smaps_rollup");
        if (!pss.isEmpty()) { ++pssSamples; totalPss+=value(pss,"Pss:"); }
        if (!helper) continue;
        ++c.helpers;
        bool compositor=false, childIo=false, main=false;
        for (const auto &task:QDir(root+"/task").entryList(QDir::Dirs|QDir::NoDotAndDotDot)) {
            const auto comm=read(root+"/task/"+task+"/comm").trimmed();
            compositor |= comm=="Compositor"; childIo |= comm=="Chrome_ChildIOT"; main |= comm=="CrRendererMain";
        }
        if (!(cmd.contains("--type=renderer") || main || (compositor&&childIo))) continue;
        ++c.renderers;
        bool namespaces=true;
        std::cout<<"renderer pid="<<pid<<" parent="<<value(status,"PPid:")<<" seccomp="<<value(status,"Seccomp:")<<" ";
        for (const auto *part:{"user","pid","net"}) {
            const auto browser=link(self+"/ns/"+part), renderer=link(root+"/ns/"+part);
            std::cout<<part<<"="<<renderer.constData()<<" ";
            namespaces &= !browser.isEmpty()&&!renderer.isEmpty()&&browser!=renderer;
        }
        std::cout<<std::endl;
        if (namespaces && value(status,"Seccomp:")==2 && value(status,"NoNewPrivs:")==1 &&
            status.contains("CapEff:\t0000000000000000") && !cmd.contains("--no-sandbox")) ++c.sandboxed;
    }
    std::cout<<name<<" main RSS="<<value(selfStatus,"VmRSS:")<<" KiB aggregate RSS="<<totalRss
            <<" KiB PSS="<<totalPss<<" KiB samples="<<pssSamples<<" helpers="<<c.helpers
            <<" renderers="<<c.renderers<<" sandboxed="<<c.sandboxed<<std::endl;
    return c;
}
QAction *action(QObject &parent, const QString &label) {
    for (auto *item:parent.findChildren<QAction *>()) if (item->text()==label) return item;
    return nullptr;
}
QVariant js(QWebEngineView *view,const QString &script) {
    bool callback=false;
    QVariant result;
    view->page()->runJavaScript(script,[&](const QVariant &value){result=value;callback=true;});
    if (!waitFor([&]{return callback;})) need(false, "JavaScript callback");
    return result;
}
}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    QElapsedTimer startup; startup.start();
    QTemporaryDir scratch;
    need(scratch.isValid(),"disposable application state");
    app.setOrganizationName("Testament Test");
    app.setApplicationName("Browser Integration");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    const auto downloadRoot = qEnvironmentVariable("TESTAMENT_TEST_BROWSER_PAYLOAD_ROOT", scratch.path());
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,downloadRoot);
    if (app.arguments().contains("--seed-download-journal")) {
        BrowserDownloads queue;
        const auto url = QUrl("http://127.0.0.1:18080/payload?private-token=secret");
        for (const auto &state : {"Downloading", "Paused", "Failed", "Completed", "Cancelled"}) {
            auto *item = queue.add(state, downloadRoot, url, false, [] {});
            need(item, "seed journal row");
            queue.update(item, state, 3, 7, QString(state) != "Downloading" && QString(state) != "Paused",
                         QString(state) == "Completed");
        }
        need(queue.add("private-fixture", downloadRoot, url, true, [] {}), "seed private row");
        std::_Exit(77);
    }
    if (app.arguments().contains("--check-download-journal")) {
        BrowserDownloads queue;
        auto *rows = queue.findChild<QListWidget *>();
        need(rows && rows->count() == 5, "private row never saved across abrupt exit");
        need(rows->item(0)->text().contains("Interrupted") && rows->item(1)->text().contains("Paused") &&
             rows->item(2)->text().contains("Failed") && rows->item(3)->text().contains("Completed") &&
             rows->item(4)->text().contains("Cancelled"), "journal restores every state safely");
        need(!rows->item(0)->toolTip().contains("private-token"), "private query metadata omitted");
        QFile payload(downloadRoot + "/Completed");
        need(payload.open(QIODevice::WriteOnly) && payload.write("payload") == 7, "disposable completed output");
        payload.close();
        QString staged;
        queue.stageCompletedFile = [&](const QString &path) { staged = path; return true; };
        QPushButton *stage = nullptr;
        for (auto *button : queue.findChildren<QPushButton *>())
            if (button->text() == "Add to transfer queue") stage = button;
        auto *completed = rows->item(3);
        queue.update(completed, "Completed", 7, 7, true, true);
        rows->setCurrentItem(completed);
        need(stage && stage->isEnabled(), "restored completed non-private file can be staged");
        stage->click();
        need(staged == downloadRoot + "/Completed", "explicit handoff forwards only the local path");
        auto *privateFile = queue.add("Completed", downloadRoot, QUrl("https://example.invalid"), true, [] {});
        queue.update(privateFile, "Completed", 7, 7, true, true);
        rows->setCurrentItem(privateFile);
        need(!stage->isEnabled(), "private completed files cannot enter persistent transfer queue");
        delete rows->takeItem(rows->row(privateFile));
        rows->setCurrentItem(completed);
        for (auto *button : queue.findChildren<QPushButton *>())
            if (button->text() == "Remove record") button->click();
        need(rows->count() == 4 && read(downloadRoot + "/Completed") == "payload", "record removal preserves the file");
        QTimer::singleShot(0, &queue, [&] {
            for (auto *widget : QApplication::topLevelWidgets())
                if (auto *dialog = qobject_cast<QMessageBox *>(widget)) dialog->button(QMessageBox::Yes)->click();
        });
        for (auto *button : queue.findChildren<QPushButton *>())
            if (button->text().startsWith("Clear history")) button->click();
        BrowserDownloads cleared;
        need(cleared.findChild<QListWidget *>()->count() == 0 &&
             read(downloadRoot + "/Completed") == "payload", "clear history persists and preserves the file");
        std::cout << "Browser journal abrupt exit, privacy, removal and clearing PASS" << std::endl;
        return 0;
    }
    qputenv("TESTAMENT_PERSONAL_DB",scratch.filePath("personal.sqlite").toUtf8());
    qputenv("TESTAMENT_CONNECTIONS_DB",scratch.filePath("connections.sqlite").toUtf8());
    qputenv("TESTAMENT_ATLAS_DB",scratch.filePath("atlas.sqlite").toUtf8());
    qputenv("TESTAMENT_MODULE_DIR",scratch.filePath("modules").toUtf8());
    QSettings().setValue("browser/downloadParent",downloadRoot);
    QSettings().setValue("theme/modern", true);
    const bool wayland = app.platformName().startsWith("wayland");
    QFile theme(":/testament-artwork/modern.qss");
    if (theme.open(QIODevice::ReadOnly)) app.setStyleSheet(QString::fromUtf8(theme.readAll()));
    MainWindow window;
    window.resize(800,600);
    window.show();
    app.processEvents();
    std::cout<<"first window "<<startup.elapsed()<<" ms"<<std::endl;
    need(!window.findChild<QWidget *>("testamentBrowser") && snapshot("before").helpers==0,
         "no browser workspace or helpers at Testament startup");

    auto *open = action(window,"Browser");
    need(open!=nullptr,"Browser available from application workspace menu");
    QElapsedTimer load; load.start();
    auto primary = [&window](const QString &name) -> QToolButton * {
        for (auto *button : window.findChildren<QToolButton *>("navButton"))
            if (button->text() == name && button->isVisible()) return button;
        return nullptr;
    };
    need(primary("Browser") && primary("Downloads"), "Browser and independent Downloads appear in Modern primary navigation");
    primary("Browser")->click();
    std::cout<<"browser workspace creation "<<load.elapsed()<<" ms"<<std::endl;
    auto *browser=window.findChild<QWidget *>("testamentBrowser");
    need(browser&&browser->isVisible(),"lazy workspace created by activation");
    auto *tabs=browser->findChild<QTabWidget *>();
    auto *address=browser->findChild<QLineEdit *>();
    need(tabs && address && (wayland || window.size()==QSize(800,600)), "browser fits the current viewport");
    auto current=[&]{return qobject_cast<QWebEngineView *>(tabs->currentWidget());};
    need(waitFor([&]{return current() && !current()->page()->isLoading() && current()->title()=="Testament Browser";}),"offline home loads");
    std::cout<<"first offline page "<<load.elapsed()<<" ms"<<std::endl;
    const auto viewports = wayland ? QList<QSize>{window.size()} :
        QList<QSize>{QSize(800,600), QSize(1024,768), QSize(1280,720), QSize(1920,1080)};
    for (const auto size : viewports) {
        if (!wayland) window.resize(size);
        app.processEvents();
        need((wayland || window.size()==size) && address->isVisible() &&
             window.childAt(address->mapTo(&window,address->rect().center()))==address,
             "browser address reachable at requested resolution");
        const auto directory = qEnvironmentVariable("TESTAMENT_SCREENSHOTS");
        if (!directory.isEmpty() && size == QSize(800,600) &&
            !app.arguments().contains("--check-reset-after-restart"))
            need(window.grab().save(directory + "/browser-800x600.png"),"offscreen Browser screenshot");
    }
    if (!wayland) window.resize(800,600);
    browser->setFocus();
    QKeyEvent focusAddress(QEvent::KeyPress,Qt::Key_L,Qt::ControlModifier);
    QApplication::sendEvent(browser,&focusAddress);
    need(waitFor([&]{return address->hasFocus();}),"Ctrl+L focuses the visible browser address");
    need(js(current(), "document.querySelector('h1').textContent").toString() == "Testament Browser", "offline renderer content");
    need(js(current(), "document.querySelectorAll('a[href]').length >= 4 && "
        "document.querySelectorAll('img, iframe, script, link').length === 0").toBool(),
        "resource links render without external page assets");
    auto *blankStart = action(*browser, "Blank start page");
    need(blankStart && action(*browser, "Start page links…"), "start page controls are available");
    blankStart->setChecked(true);
    need(waitFor([&]{return current()->url() == QUrl("about:blank") &&
        !current()->page()->isLoading();}), "blank start page shows about:blank");
    blankStart->setChecked(false);
    need(waitFor([&]{return current()->title()=="Testament Browser" &&
        !current()->page()->isLoading();}), "resource start page can be restored");
    const auto first=snapshot("one tab");
    need(first.renderers>0&&first.renderers==first.sandboxed,"integrated renderer has seccomp and separate namespaces");
    std::cout<<"WebEngine "<<qWebEngineVersion()<<" Chromium "<<qWebEngineChromiumVersion()
             <<" patch "<<qWebEngineChromiumSecurityPatchVersion()<<std::endl;
    auto go=[&](const QString &url,const QString &title) {
        auto *view=current();
        bool done=false,ok=false;
        auto connection=QObject::connect(view,&QWebEngineView::loadFinished,[&](bool result){done=true;ok=result;});
        address->setText(url);
        QMetaObject::invokeMethod(address,"returnPressed");
        const QUrl requested(url);
        const auto success=waitFor([&]{
            const auto shown=view->url();
            return done && !view->page()->isLoading() &&
                (shown == requested || view->page()->requestedUrl() == requested ||
                    (requested.path() == "/redirect" && shown.path() == "/page"));
        });
        std::cout<<"navigation "<<url.toStdString()<<" finished="<<success<<" ok="<<ok
                 <<" title="<<view->title().toStdString()<<std::endl;
        QObject::disconnect(connection);
        return success&&ok&&view->title()==title;
    };
    if (app.arguments().contains("--check-reset-after-restart")) {
        need(go("http://127.0.0.1:18080/page","Fixture page"),"open same profile after process restart");
        need(js(current(),"localStorage.getItem('fixture')===null && !document.cookie.includes('fixture=')").toBool(),
             "normal browser storage remains empty after process restart");
        js(current(),"window.resetDb=false; indexedDB.databases().then(d=>window.resetDb=d.length===0);");
        need(waitFor([&]{return js(current(),"window.resetDb").toBool();}),"IndexedDB stays empty after process restart");
        if (qEnvironmentVariableIsSet("TESTAMENT_TEST_BROWSER_PAYLOAD_ROOT")) {
            QDirIterator files(downloadRoot + "/browser-downloads", QStringList{"fixture.bin"},
                               QDir::Files, QDirIterator::Subdirectories);
            int completed = 0;
            while (files.hasNext())
                if (read(files.next()) == "authenticated browser fixture") ++completed;
            need(completed == 2, "both completed Browser payloads persist on disk across process restart");
            QListWidget *restoredQueue = nullptr;
            for (auto *list : window.findChildren<QListWidget *>())
                if (list->accessibleName() == "Browser download queue") restoredQueue = list;
            need(restoredQueue && restoredQueue->count() == 4, "Browser download records restored after restart");
            int completedRecords = 0;
            int cancelled = 0;
            int paused = 0;
            for (int row = 0; row < restoredQueue->count(); ++row) {
                const auto label = restoredQueue->item(row)->text();
                completedRecords += label.contains("Completed");
                cancelled += label.contains("Cancelled");
                paused += label.contains("Paused");
            }
            need(completedRecords == 2 && cancelled == 1 && paused == 1, "Browser download terminal states restored");
        }
        QTimer::singleShot(0, &window, &QWidget::close);
        return app.exec();
    }
    need(go("http://127.0.0.1:18080/login","Fixture login"),"HTTP login and session cookie");
    need(js(current(),"document.cookie.includes('fixture=approved') && getComputedStyle(document.body).color === 'rgb(1, 2, 3)'").toBool(),
         "JavaScript, CSS and cookie access");
    need(js(current(),"localStorage.setItem('fixture','normal'); localStorage.getItem('fixture')").toString()=="normal",
        "normal local storage");
    need(go("http://127.0.0.1:18080/redirect","Fixture page"),"loopback redirect");
    current()->back();
    need(waitFor([&]{return current()->title()=="Fixture login";}),"Back");
    current()->forward();
    need(waitFor([&]{return current()->title()=="Fixture page";}),"Forward");
    need(go("https://localhost:18443/page","Fixture page"),"trusted loopback HTTPS");
    need(!go("https://127.0.0.1:18443/page","Fixture page"),"wrong-host certificate rejected");
    need(!go("https://localhost:18444/page","Fixture page"),"untrusted certificate rejected");
    need(go("https://localhost:18443/page","Fixture page"),"restore trusted origin");
    js(current(),"window.result = ''; navigator.geolocation.getCurrentPosition(() => {window.result='allowed'},e=>{window.result=e.code}); 'started'");
    need(waitFor([&]{return js(current(),"window.result").toInt()==1;},4000),"geolocation permission denied");
    need(js(current(),"window.open('http://127.0.0.1:18080/page') === null").toBool(),"script popup suppressed");
    js(current(),"window.notice='pending'; Notification.requestPermission().then(p=>window.notice=p); 'started'");
    need(waitFor([&]{return browser->findChild<QMessageBox *>("notificationConsent");}),"native notification consent prompt");
    browser->findChild<QMessageBox *>("notificationConsent")->button(QMessageBox::Yes)->click();
    need(waitFor([&]{return js(current(),"window.notice").toString()=="granted";}),"explicit notification consent reaches site");
    auto *profile = current()->page()->profile();
    using Permission = QWebEnginePermission;
    need(profile->queryPermission(QUrl("https://localhost:18443"), Permission::PermissionType::Notifications).state()
             == Permission::State::Granted &&
         profile->queryPermission(QUrl("https://localhost:18444"), Permission::PermissionType::Notifications).state()
             != Permission::State::Granted, "grants are scoped by origin and port");
    auto *permissionMenu = action(*browser, "Site permissions…");
    need(permissionMenu,"site permission management action");
    QTimer::singleShot(30, [&] {
        for (auto *widget : QApplication::topLevelWidgets()) {
            auto *box = qobject_cast<QMessageBox *>(widget);
            if (!box || box->windowTitle() != "Site permissions") continue;
            for (auto *button : box->buttons())
                if (button->text() == "Reset site decisions") { button->click(); return; }
            box->reject();
        }
    });
    permissionMenu->trigger();
    need(profile->queryPermission(QUrl("https://localhost:18443"), Permission::PermissionType::Notifications).state()
             == Permission::State::Ask, "site permission UI revokes the grant");

    need(go("http://127.0.0.1:18080/page","Fixture page"),"restore HTTP session origin");
    auto *normal=current();
    auto *privateTab=action(*browser,"New private tab");
    need(privateTab!=nullptr,"private tab action");
    privateTab->trigger();
    need(waitFor([&]{return current()->title()=="Testament Browser" &&
        !current()->page()->isLoading();}) &&
        js(current(), "document.querySelectorAll('a').length === 0").toBool(),
        "private start page omits links and bookmarks");
    need(current()->page()->profile()->isOffTheRecord() &&
        go("http://127.0.0.1:18080/private","Private fixture"),"separate private profile");
    need(js(current(),"!document.cookie.includes('fixture=') && localStorage.getItem('fixture')===null").toBool(),
         "private profile isolated from cookie and local storage");
    bool recordedPrivate = false;
    for (const auto &entry : QSettings().value("browser/history").toList())
        recordedPrivate |= entry.toMap().value("url").toString().contains("/private");
    need(!recordedPrivate,"private URL omitted from history");
    QMetaObject::invokeMethod(tabs,"tabCloseRequested",Q_ARG(int,tabs->currentIndex()));
    need(current()==normal && !current()->page()->profile()->isOffTheRecord(),"close private profile");

    const auto previousUrl=current()->url();
    address->setText("file:///etc/hostname");
    QMetaObject::invokeMethod(address,"returnPressed");
    need(current()->url()==previousUrl,"local filesystem URL refused at native navigation");
    js(current(),"window.fileDenied = 0; fetch('file:///etc/hostname').then(()=>window.fileDenied=-1,()=>window.fileDenied=1); 'started'");
    need(waitFor([&]{return js(current(),"window.fileDenied").toInt()==1;}),"page cannot fetch local files");
    js(current(),"window.audioDuration = 0; window.fixtureAudio = new Audio('/tone.wav'); fixtureAudio.onloadedmetadata = () => window.audioDuration = fixtureAudio.duration; 'started'");
    need(waitFor([&]{return js(current(),"window.audioDuration").toDouble()>1;}),"HTML5 WAV metadata decoded");
    js(current(),"window.videoWidth = 0; window.fixtureVideo = document.createElement('video'); fixtureVideo.onloadedmetadata=()=>window.videoWidth=fixtureVideo.videoWidth; fixtureVideo.src='/video.mp4'; 'started'");
    need(waitFor([&]{return js(current(),"window.videoWidth").toInt()>0;}),"HTML5 MP4 metadata decoded");
    js(current(),"window.socketReply = ''; window.fixtureSocket = new WebSocket('ws://127.0.0.1:18080/socket'); fixtureSocket.onmessage=e=>{window.socketReply=e.data;fixtureSocket.close()}; 'started'");
    need(waitFor([&]{return js(current(),"window.socketReply").toString()=="loopback websocket";}),"WebSocket message delivered on loopback");
    const auto codec=js(current(),"[document.createElement('video').canPlayType('video/webm; codecs=vp8'),document.createElement('video').canPlayType('video/mp4; codecs=avc1.42E01E'),document.createElement('audio').canPlayType('audio/mpeg')].join(',')").toString();
    std::cout<<"WebM VP8, MP4 AVC, MP3 support: "<<codec.toStdString()<<std::endl;
    js(current(),"window.indexDone=false; const request = indexedDB.open('fixture-db',1); request.onsuccess=()=>{ request.result.close(); window.indexDone=true }; 'started'");
    need(waitFor([&]{return js(current(),"window.indexDone").toBool();}),"IndexedDB opens for local origin");

    QTimer bookmarkDialog;
    QObject::connect(&bookmarkDialog,&QTimer::timeout,[&] {
        for (auto *widget : QApplication::topLevelWidgets()) {
            auto *dialog=qobject_cast<QInputDialog *>(widget);
            if (dialog && dialog->windowTitle()=="Bookmark page") {
                dialog->setTextValue("Saved loopback fixture");
                dialog->accept();
            }
        }
    });
    auto *bookmark=action(*browser,"Bookmark page…");
    need(bookmark!=nullptr,"bookmark action");
    bookmarkDialog.start(20); bookmark->trigger(); bookmarkDialog.stop();
    need(!QSettings().value("browser/bookmarks").toList().isEmpty(),"bookmark stored");

    QTimer accept;
    accept.setInterval(20);
    QObject::connect(&accept,&QTimer::timeout,[&] {
        for (auto *widget:QApplication::topLevelWidgets()) {
            auto *box=qobject_cast<QMessageBox *>(widget);
            if (box&&box->windowTitle()=="Accept browser download") box->button(QMessageBox::Yes)->click();
        }
    });
    accept.start();
    current()->page()->download(QUrl("http://127.0.0.1:18080/download"));
    QListWidget *queue=nullptr;
    for(auto *list:window.findChildren<QListWidget *>()) if(list->accessibleName()=="Browser download queue") queue=list;
    need(queue&&waitFor([&]{return queue->count()==1&&queue->item(0)->text().contains("Completed");}),
         "authenticated browser-managed download reached unified Downloads");
    const auto folder=queue->item(0)->data(Qt::UserRole+1).toString();
    need(folder.startsWith(downloadRoot+"/browser-downloads/") &&
          read(folder+"/fixture.bin")=="authenticated browser fixture", "exact payload in private staging");
    current()->page()->download(QUrl("http://127.0.0.1:18080/download"));
    need(waitFor([&]{return queue->count()==2 && queue->item(1)->text().contains("Completed");}),
         "duplicate filename completes independently");
    need(queue->item(1)->data(Qt::UserRole+1).toString()!=folder,"duplicate filename uses a unique staging directory");
    current()->page()->download(QUrl("http://127.0.0.1:18080/slow"));
    need(waitFor([&]{return queue->count()==3 && queue->item(2)->text().contains("Downloading");}),"slow authenticated transfer started");
    queue->setCurrentRow(2);
    QPushButton *pause = nullptr;
    for (auto *button : window.findChildren<QPushButton *>())
        if (button->text() == "Pause selected") pause = button;
    need(pause && pause->isEnabled(), "live Browser pause action");
    pause->click();
    need(waitFor([&]{return queue->item(2)->text().contains("Paused") && pause->text()=="Resume selected";}),
         "Browser download pauses and updates the journal");
    pause->click();
    need(waitFor([&]{return queue->item(2)->text().contains("Downloading");}), "Browser download resumes in the live session");
    QPushButton *cancel=nullptr;
    for(auto *button:window.findChildren<QPushButton *>()) if(button->text()=="Cancel selected") cancel=button;
    need(cancel!=nullptr,"unified queue cancel action");
    cancel->click();
    need(waitFor([&]{return queue->item(2)->text().contains("Cancelled");}),"browser-managed transfer cancellation");
    accept.stop();

    for (int count:{3,5}) {
        while(tabs->count()<count) {
            for (auto *button:browser->findChildren<QToolButton *>())
                if(button->accessibleName()=="New browser tab"){button->click();break;}
            need(waitFor([&]{return current()->title()=="Testament Browser";}),"additional offline tab");
        }
        snapshot(count==3?"three tabs":"five tabs");
    }
    while(tabs->count()>1) QMetaObject::invokeMethod(tabs,"tabCloseRequested",Q_ARG(int,tabs->count()-1));
    snapshot("after closing extra tabs");
    auto *close=action(*browser,"Close browser");
    need(close!=nullptr,"close browser action");
    close->trigger();
    need(waitFor([&]{return !window.findChild<QWidget *>("testamentBrowser");}),"workspace closed");
    snapshot("after workspace close");
    open->trigger();
    need(waitFor([&]{return window.findChild<QWidget *>("testamentBrowser");}),"browser can reactivate");
    browser=window.findChild<QWidget *>("testamentBrowser");
    tabs=browser->findChild<QTabWidget *>();
    address=browser->findChild<QLineEdit *>();
    need(waitFor([&]{return current()->title()=="Testament Browser";}),"reactivated offline home");
    need(go("http://127.0.0.1:18080/page","Fixture page"),"reopen normal browser profile");
    need(js(current(),"document.cookie.includes('fixture=approved') && localStorage.getItem('fixture')==='normal'").toBool(),
         "normal cookie and storage survived closing the browser workspace");
    need(QSettings().value("browser/bookmarks").toList().first().toMap().value("title").toString()=="Saved loopback fixture",
         "bookmark persists across workspace reactivation");
    QTimer consent;
    QObject::connect(&consent,&QTimer::timeout,[&] {
        for (auto *widget:QApplication::topLevelWidgets()) {
            auto *box=qobject_cast<QMessageBox *>(widget);
            if (box && box->button(QMessageBox::Yes) && (box->windowTitle()=="Browser privacy" ||
                box->windowTitle()=="Clear browser history" || box->windowTitle()=="Reset normal site data"))
                box->button(QMessageBox::Yes)->click();
        }
    });
    auto *clearCookies=action(*browser,"Clear cookies and cache…");
    auto *clearHistory=action(*browser,"Clear history…");
    need(clearCookies&&clearHistory,"separate privacy controls");
    consent.start(20);
    clearCookies->trigger();
    need(waitFor([&]{return !js(current(),"document.cookie.includes('fixture=approved')").toBool();}),"cookie clearing takes effect");
    need(!QSettings().value("browser/history").toList().isEmpty(),"normal history persisted");
    clearHistory->trigger();
    consent.stop();
    need(QSettings().value("browser/history").toList().isEmpty(),"clear browsing history");
    const auto renderer=current()->page()->renderProcessPid();
    const auto rendererPath=QString("/proc/%1").arg(renderer);
    need(renderer>1 && renderer!=getpid() &&
         read(rendererPath+"/cmdline").split('\0').first().contains("QtWebEngineProcess") &&
         value(read(rendererPath+"/status"),"Seccomp:")==2,
         "identify sandboxed fixture renderer before termination");
    bool stopped=false;
    QObject::connect(current(),&QWebEngineView::renderProcessTerminated,[&](auto, int){ stopped=true; });
    need(kill(pid_t(renderer),SIGTERM)==0 && waitFor([&]{return stopped;}),"fixture renderer termination handled");
    auto *reloadView=current();
    bool reloaded=false;
    auto reloadSignal=QObject::connect(reloadView,&QWebEngineView::loadFinished,[&](bool ok){ reloaded=ok; });
    reloadView->reload();
    need(waitFor([&]{return reloaded && reloadView->title()=="Fixture page";}),"explicit reload recovers the page");
    QObject::disconnect(reloadSignal);
    need(go("http://127.0.0.1:18080/login","Fixture login"),"repopulate cookie before site reset");
    need(js(current(),"localStorage.getItem('fixture')==='normal'").toBool(),"persistent storage exists before reset");
    auto *reset=action(*browser,"Reset normal site data…");
    need(reset,"normal profile reset action");
    consent.start(20);
    reset->trigger();
    consent.stop();
    need(waitFor([&]{return current() && current()->title()=="Testament Browser";}),"reset returns to offline page");
    need(go("http://127.0.0.1:18080/page","Fixture page"),"normal profile opens after reset");
    need(js(current(),"localStorage.getItem('fixture')===null && !document.cookie.includes('fixture=')").toBool(),
         "normal storage and cookies cleared");
    js(current(),"window.resetDb=false; const r=indexedDB.databases(); r.then(d=>window.resetDb=d.length===0);");
    need(waitFor([&]{return js(current(),"window.resetDb").toBool();}),"IndexedDB cleared");
    need(!QSettings().value("browser/bookmarks").toList().isEmpty(),"profile reset preserves bookmarks");
    accept.start(20);
    current()->page()->download(QUrl("http://127.0.0.1:18080/slow-public"));
    need(waitFor([&]{return queue->count()==4 && queue->item(3)->text().contains("Downloading");}),
         "second slow Browser download began");
    accept.stop();
    queue->setCurrentRow(3);
    pause->click();
    need(waitFor([&]{return queue->item(3)->text().contains("Paused");}), "leave download paused at graceful close");
    QElapsedTimer shutdown; shutdown.start();
    QTimer::singleShot(0, &window, &QWidget::close);
    const auto status = app.exec();
    std::cout<<"window close "<<shutdown.elapsed()<<" ms; Qt event loop status "<<status<<std::endl;
    return status;
}
