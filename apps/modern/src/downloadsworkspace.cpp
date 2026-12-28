#ifdef TESTAMENT_WEBENGINE
#include "browserdownloads.h"
#endif
#include "recoveryworkspace.h"
#ifdef TESTAMENT_TORRENT
#include "torrentworkspace.h"
#endif
#include <QTabBar>
#include <QStackedWidget>
#include <QJsonObject>
#include "communitydirectory.h"
#include "scriptureinstall.h"
#include "downloadsworkspace.h"
#include "reviewedresource.h"
#include <QProgressDialog>
#include <QScopedValueRollback>
#include <QCoreApplication>
#include "networkdirectory.h"
#include "nzbimport.h"
#include "sftpbrowser.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QMenu>
#include <QToolButton>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {
QString stagingRoot() {
    const auto configured=QSettings().value("downloads/stagingRoot").toString();
    if (!configured.isEmpty()) return configured;
    return QFileInfo(QSettings().fileName()).absolutePath()+"/testament-downloads";
}
QUrl promptUrl(QWidget *parent) {
    bool ok=false;
    const auto input=QInputDialog::getText(parent,"Add or restore source","HTTP, HTTPS, FTP or implicit FTPS URL (without credentials)",
                                          QLineEdit::Normal,{},&ok);
    if (!ok) return {};
    QUrl url(input.trimmed(),QUrl::StrictMode);
    if (!url.userInfo().isEmpty() || !TransferQueue::validAcquisitionUrl(url)) {
        QMessageBox::warning(parent,"Invalid source","Enter a supported file URL without user information.");
        return {};
    }
    if (url.scheme()=="http" || url.scheme()=="ftp") {
        const auto protocol=url.scheme().toUpper();
        if (QMessageBox::question(parent,"Unencrypted transfer",
            protocol+" sends data unencrypted. Permit this source?",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return {};
    }
    if (url.scheme()=="ftps") {
        const auto user=QInputDialog::getText(parent,"FTPS login","Username (blank for anonymous)",
            QLineEdit::Normal,{},&ok);
        if (!ok) return {};
        if (!user.isEmpty()) {
            auto password=QInputDialog::getText(parent,"FTPS login","Session password",QLineEdit::Password,{},&ok);
            if (!ok) return {};
            url.setUserName(user);
            url.setPassword(password);
            password.fill(QChar(0));
            if (!TransferQueue::validAcquisitionUrl(url)) return {};
        }
    }
    return url;
}
}

DownloadsWorkspace::DownloadsWorkspace(QWidget *parent)
    : QWidget(parent),queue(stagingRoot(),this) {
    const auto applyNewsLimits=[this] {
        QSettings settings;
        queue.setNewsLimits(qBound(1,settings.value("downloads/newsDecodedMiB",512).toInt(),512)*1024LL*1024,
                            qBound(1,settings.value("downloads/newsEncodedMiB",1024).toInt(),1024)*1024LL*1024);
    };
    applyNewsLimits();
    auto *outer=new QVBoxLayout(this);
    auto *tabs=new QTabBar;
    tabs->addTab("Queue");
    tabs->addTab("Completed");
    tabs->addTab("Sources");
    outer->addWidget(tabs);
    auto *pages=new QStackedWidget;
    outer->addWidget(pages,1);
    auto *transfers=new QWidget;
    pages->addWidget(transfers);
    auto *sourcePage=new QWidget;
    pages->addWidget(sourcePage);
#ifdef TESTAMENT_TORRENT
    tabs->addTab("Torrent");
    pages->addWidget(createTorrentWorkspace(stagingRoot(), pages));
#endif

    const int recoveryIndex = tabs->addTab("Verification and Repair");
    pages->addWidget(createRecoveryWorkspace(stagingRoot(), pages,
        [this] { return selected().id; }, [this](const QString &id) { return queue.destination(id); }));
#ifdef TESTAMENT_WEBENGINE
    tabs->addTab("Browser files");
    browserQueue = new BrowserDownloads(pages);
    pages->addWidget(browserQueue);
    browserQueue->stageCompletedFile = [this](const QString &path) {
        const auto id = queue.addLocal(path);
        if (id.isEmpty()) return false;
        openJob(id);
        return true;
    };
#endif
    auto *sourceLayout=new QVBoxLayout(sourcePage);
    auto *sourcePicker=new QComboBox;
    sourcePicker->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    sourcePicker->setMinimumContentsLength(20);
    sourcePicker->setAccessibleName("Download source directory");
    sourcePicker->setPlaceholderText("Select a repository or provider");
    auto *sourceDetails=new QPlainTextEdit;
    sourceDetails->setReadOnly(true);
    sourceLayout->addWidget(sourcePicker);
    sourceLayout->addWidget(sourceDetails,1);
    const auto updateSources=[=] {
        sourcePicker->clear();
        for (const auto &protocol : {"FTP","FTPS","SFTP","Usenet"})
            for (const auto &value : communityEntries(protocol)) {
                const auto row=value.toObject();
                if (QString(protocol)=="Usenet" && !row.value("target").toString().isEmpty()) continue;
                sourcePicker->addItem(row.value("name").toString()+" · "+protocol,row.toVariantMap());
            }
        sourcePicker->setCurrentIndex(-1);
    };
    connect(sourcePicker,&QComboBox::currentIndexChanged,this,[=] {
        const auto row=sourcePicker->currentData().toMap();
        if (row.isEmpty()) {
            sourceDetails->setPlainText("Inspect repositories and providers here. Queue an exact file URL from Queue, or choose a compatible server when importing NZB.");
            return;
        }
        sourceDetails->setPlainText(QString("%1 · %2\n%3%4\n\n%5\n\n%6")
            .arg(row.value("protocol").toString(),row.value("status").toString(),row.value("host").toString(),
                 row.value("target").toString(),row.value("notes").toString(),row.value("source").toString()));
    });
    auto *directory=new QPushButton("Manage shared directory…");
    sourceLayout->addWidget(directory,0,Qt::AlignLeft);
    connect(directory,&QPushButton::clicked,this,[=,this] {
        showCommunityDirectory(this);
        updateSources();
    });
    auto *layout=new QVBoxLayout(transfers);
    layout->setContentsMargins(0,0,0,0);

    auto *sources=new QHBoxLayout;
    filter=new QComboBox;
    filter->addItems({"All transfers","Active","Queued","Completed","Failed","Awaiting import"});
    sources->addWidget(filter,1);
    auto *addTransfer=new QToolButton;
    addTransfer->setText("Add transfer");
    addTransfer->setPopupMode(QToolButton::InstantPopup);
    auto *addMenu=new QMenu(addTransfer);
    addTransfer->setMenu(addMenu);
    auto *addUrl=addMenu->addAction("Add URL…");
    auto *addLocal=addMenu->addAction("Add local file…");
    sources->insertWidget(0,addTransfer);

    connect(tabs,&QTabBar::currentChanged,this,[=,this](int index) {
        pages->setCurrentIndex(qMax(0, index - 1));
        if (index==2) updateSources();
        if (index<2) filter->setCurrentIndex(index==1 ? 3 : 0);
        addTransfer->setVisible(index==0);
    });
    tabs->setObjectName("downloadsSections");
    layout->addLayout(sources);
    table=new QTableWidget(0,6);
    table->setAccessibleName("Downloads transfer table");
    table->setObjectName("downloadsTransferTable");
    table->verticalHeader()->hide();
    table->setHorizontalHeaderLabels({"Filename","Source","Protocol","Status","Progress","Speed"});
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table,1);
    auto *actions=new QHBoxLayout;
    startButton=new QPushButton("Start / Retry");
    cancelButton=new QPushButton("Cancel");
    pauseButton=new QPushButton("Pause");
    auto *more=new QToolButton;
    more->setText("Transfer actions");
    auto *menu=new QMenu(more);
    more->setMenu(menu);
    more->setPopupMode(QToolButton::InstantPopup);
    importButton=menu->addAction("Review import…");
    studyButton=menu->addAction("Save reference to Study");
    auto *exportCopy = menu->addAction(tr("Save verified copy…"));
    connect(menu, &QMenu::aboutToShow, this, [this, exportCopy] {
        exportCopy->setEnabled(selected().state == "Completed");
    });
    connect(exportCopy, &QAction::triggered, this, [this, exporting = false]() mutable {
        if (exporting) return;
        QScopedValueRollback guard(exporting, true);
        const auto job = selected();
        if (job.state != "Completed") return;
        const auto name = QFileInfo(queue.destination(job.id)).fileName();
        const auto target = QFileDialog::getSaveFileName(this, tr("Save verified copy"), name, {},
                                                         nullptr, QFileDialog::DontConfirmOverwrite);
        if (target.isEmpty()) return;
        QProgressDialog progress(tr("Copying and verifying staged SHA-256…"), tr("Cancel"), 0, 1000, this);
        progress.setWindowModality(Qt::WindowModal);
        progress.setMinimumDuration(250);
        const auto error = queue.saveVerifiedCopy(job.id, target, [&](qint64 bytes, qint64 size) {
            progress.setValue(size > 0 ? int(bytes * 999 / size) : 0);
            QCoreApplication::processEvents();
            return !progress.wasCanceled();
        });
        if (!progress.wasCanceled() && !error.isEmpty())
            QMessageBox::warning(this, tr("Verified copy"), error);
        else if (error.isEmpty())
            detail->setText(tr("Verified copy saved to %1").arg(target));
    });
    folderButton=menu->addAction("Open folder");
    priorityButton=menu->addAction("Move up");
    auto *moveDown=menu->addAction("Move down");
    connect(moveDown,&QAction::triggered,this,[this] {
        const auto job=selected();
        if (job.state=="Queued") queue.moveLater(job.id);
    });
    connect(menu,&QMenu::aboutToShow,this,[this,moveDown] { moveDown->setEnabled(selected().state=="Queued"); });
    connect(menu->addAction("Verify or repair selected transfer…"), &QAction::triggered, this, [this,tabs,recoveryIndex] {
        if (!selected().id.isEmpty()) tabs->setCurrentIndex(recoveryIndex);
    });
    auto *details=menu->addAction("Transfer details…");
    connect(details,&QAction::triggered,this,[this] {
        const auto job=selected();
        if (job.id.isEmpty()) return;
        QDialog dialog(this);
        dialog.setWindowTitle("Transfer details");
        auto *layout=new QVBoxLayout(&dialog);
        auto *text=new QPlainTextEdit;
        text->setReadOnly(true);
        text->setPlainText(QString("%1 • %2\n%3\nDestination: %4\nCreated: %5\nStarted: %6\n"
                                   "Finished: %7\nBytes: %8 / %9\nAttempts: %10\n%11\n%12\nSHA-256: %13")
            .arg(job.protocol,job.state,job.source,queue.destination(job.id),job.created.toString(Qt::ISODate),
                 job.started.toString(Qt::ISODate),job.finished.toString(Qt::ISODate))
            .arg(job.received).arg(job.total<0?QString("Unknown"):QString::number(job.total))
            .arg(job.attempts).arg(job.note,job.error,job.digest));
        const auto verification = QSettings().value("recovery/status/" + job.id).toString();
        if (!verification.isEmpty()) text->appendPlainText("\nRecovery: " + verification);
        layout->addWidget(text);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Close);
        layout->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        dialog.resize(520,340);
        dialog.exec();
    });
    discardButton=menu->addAction("Discard partial");
    removeButton=menu->addAction("Remove record");
    auto *newsLogin=menu->addAction("Set Usenet session login…");
    connect(newsLogin,&QAction::triggered,this,[this] {
        const auto job=selected();
        if (!queue.isNewsStream(job.id)) {
            QMessageBox::information(this,"Usenet login","Select a streamed Usenet job first.");
            return;
        }
        bool ok=false;
        const auto user=QInputDialog::getText(this,"Usenet login","Username (blank clears the login)",
            QLineEdit::Normal,{},&ok);
        if (!ok) return;
        QString password;
        if (!user.isEmpty()) password=QInputDialog::getText(this,"Usenet login","Session password",QLineEdit::Password,{},&ok);
        if (ok && !queue.setNewsLogin(job.id,user.toUtf8(),password.toUtf8()))
            QMessageBox::warning(this,"Usenet login","Could not apply the login to this job.");
        password.fill(QChar(0));
    });
    auto *nzb=menu->addAction("Import NZB and choose a file…");
    connect(nzb,&QAction::triggered,this,[this] {
        const auto path=QFileDialog::getOpenFileName(this,"Select local NZB",{},"NZB files (*.nzb)");
        if (path.isEmpty()) return;
        QFile input(path);
        QString error="Could not read the NZB.";
        QList<NzbFile> files;
        if (input.open(QIODevice::ReadOnly)) files=parseNzb(input.read(1024*1024+1),error);
        if (files.isEmpty()) {
            QMessageBox::warning(this,"NZB preview",error);
            return;
        }
        QDialog preview(this);
        preview.setWindowTitle("Select NZB files");
        auto *layout=new QVBoxLayout(&preview);
        auto *items=new QListWidget;
        items->setAccessibleName("NZB file selection");
        layout->addWidget(items);
        for (const auto &file:files) {
            auto *row=new QListWidgetItem(QString("%1 • %2 segments • %3 advertised bytes • %4")
                .arg(file.subject.left(110)).arg(file.ids.size()).arg(file.advertised).arg(file.groups.join(", ").left(120)),items);
            row->setCheckState(Qt::Unchecked);
        }
        auto *summary=new QLabel;
        layout->addWidget(summary);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        auto *all=buttons->addButton("Select all",QDialogButtonBox::ActionRole);
        auto *none=buttons->addButton("Deselect all",QDialogButtonBox::ActionRole);
        layout->addWidget(buttons);
        QList<int> selectedFiles;
        qint64 advertised=0;
        const auto update=[&] {
            selectedFiles.clear();
            advertised=0;
            for (int i=0;i<items->count();++i) if (items->item(i)->checkState()==Qt::Checked) {
                selectedFiles.append(i);
                advertised+=files.at(i).advertised;
            }
            summary->setText(QString("%1 selected • %2 advertised encoded bytes").arg(selectedFiles.size()).arg(advertised));
            buttons->button(QDialogButtonBox::Ok)->setEnabled(!selectedFiles.isEmpty());
        };
        connect(items,&QListWidget::itemChanged,&preview,update);
        const auto selectAll=[&](Qt::CheckState state) {
            const QSignalBlocker guard(items);
            for (int i=0;i<items->count();++i) items->item(i)->setCheckState(state);
            update();
        };
        connect(all,&QPushButton::clicked,&preview,[&] { selectAll(Qt::Checked); });
        connect(none,&QPushButton::clicked,&preview,[&] { selectAll(Qt::Unchecked); });
        connect(buttons,&QDialogButtonBox::accepted,&preview,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&preview,&QDialog::reject);
        update();
        preview.resize(590,360);
        if (preview.exec()!=QDialog::Accepted || selectedFiles.isEmpty()) return;
        bool ok=false;
        QList<NetworkEntry> servers;
        QStringList labels;
        for (const auto &entry : readNetworkDirectory(QSettings().value("fellowship/usenet-directory").toByteArray())) {
            if (!entry.tls || !usableEndpoint(entry)) continue;
            servers.append(entry);
            labels.append(QString("%1. %2 (%3:%4)").arg(servers.size()).arg(entry.name,entry.host).arg(entry.port));
        }
        if (servers.isEmpty()) {
            QMessageBox::information(this,"NZB preview","Add a verified TLS endpoint in Fellowship → Usenet first.");
            return;
        }
        const auto label=QInputDialog::getItem(this,"NZB server","Select a configured TLS server",labels,0,false,&ok);
        if (!ok || !labels.contains(label)) return;
        const auto &server=servers.at(labels.indexOf(label));
        QMessageBox confirm(QMessageBox::Question,"Queue NZB files",
            QString("%1 files • %2 advertised encoded bytes\nServer: %3\n\nStart each job explicitly in Downloads.")
                .arg(selectedFiles.size()).arg(advertised).arg(label),
            QMessageBox::Yes|QMessageBox::No,this);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setDefaultButton(QMessageBox::No);
        if (confirm.exec()!=QMessageBox::Yes) return;
        int added=0, duplicates=0, failed=0;
        QString first;
        for (int index:selectedFiles) {
            const auto &file=files.at(index);
            if (queue.containsNewsPlan(server.host,server.port,file.ids)) { ++duplicates; continue; }
            const auto source=QString("NZB %1 • %2").arg(QFileInfo(path).fileName().left(60),file.subject);
            const auto id=file.ids.size()==1
                ? queue.addNewsArticle(server.host,server.port,file.groups.first(),file.ids.first(),source)
                : queue.addNewsMultipart(server.host,server.port,file.groups.first(),source,file.ids);
            if (id.isEmpty()) ++failed;
            else {
                ++added;
                if (first.isEmpty()) first=id;
            }
        }
        if (!first.isEmpty()) openJob(first);
        QMessageBox::information(this,"NZB queue",
            QString("Queued: %1 • Duplicate: %2 • Failed: %3").arg(added).arg(duplicates).arg(failed));
    });
    auto *limits=menu->addAction("Set Usenet size limits…");
    connect(limits,&QAction::triggered,this,[this,applyNewsLimits] {
        if (queue.activeCount()) {
            QMessageBox::information(this,"Usenet size limits","Finish the current transfer before changing limits.");
            return;
        }
        QSettings settings;
        bool ok=false;
        const auto decoded=QInputDialog::getInt(this,"Usenet size limits","Maximum decoded file size (MiB)",
            settings.value("downloads/newsDecodedMiB",512).toInt(),1,512,1,&ok);
        if (!ok) return;
        const auto encoded=QInputDialog::getInt(this,"Usenet size limits","Maximum encoded response per attempt (MiB)",
            settings.value("downloads/newsEncodedMiB",1024).toInt(),1,1024,1,&ok);
        if (!ok) return;
        settings.setValue("downloads/newsDecodedMiB",decoded);
        settings.setValue("downloads/newsEncodedMiB",encoded);
        applyNewsLimits();
    });
    auto *space=menu->addAction("Show staging usage");
    connect(space,&QAction::triggered,this,[this] {
        QMessageBox::information(this,"Staging usage",queue.stagingSummary());
    });
    menu->addSeparator();
    auto *sftp=menu->addAction("Browse SFTP server…");
    connect(sftp,&QAction::triggered,this,[this] { showSftpBrowser(this,queue); });
    auto *chooseStorage=menu->addAction("Choose staging location…");
    auto *defaultStorage=menu->addAction("Use default staging location");
    connect(chooseStorage,&QAction::triggered,this,[this] {
        const auto folder=QFileDialog::getExistingDirectory(this,"Choose the parent of the private staging folder");
        if (folder.isEmpty()) return;
        const auto selected=QDir(folder).filePath("testament-downloads");
        if (QMessageBox::question(this,"Change staging location",
            "Use this location after restarting Testament? Existing files and queue records stay in the current location.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        QSettings().setValue("downloads/stagingRoot",selected);
    });
    connect(defaultStorage,&QAction::triggered,this,[this] {
        if (QMessageBox::question(this,"Use default staging",
            "Return to the default location after restarting Testament? Existing files will stay where they are.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)
            QSettings().remove("downloads/stagingRoot");
    });
    for (auto *button : {startButton,cancelButton,pauseButton}) actions->addWidget(button);
    actions->addWidget(more);
    actions->addStretch();
    layout->addLayout(actions);
    connect(pauseButton,&QPushButton::clicked,this,[this] { queue.pause(selected().id); });
    connect(discardButton,&QAction::triggered,this,[this] {
        if (QMessageBox::question(this,"Discard partial","Delete these partial bytes so the transfer can restart?",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)
            queue.discardPartial(selected().id);
    });
    connect(importButton,&QAction::triggered,this,[this,checking=false]() mutable {
        if (checking) return;
        QScopedValueRollback<bool> guard(checking,true);
        const auto job=selected();
        QProgressDialog dialog("Verifying staged SHA-256…","Cancel",0,1000,this);
        dialog.setWindowModality(Qt::WindowModal);
        dialog.setMinimumDuration(250);
        const auto path=queue.verifiedPath(job.id,[&](qint64 done,qint64 total) {
            dialog.setValue(total>0 ? int(done*999/total) : 0);
            QCoreApplication::processEvents();
            return !dialog.wasCanceled();
        });
        if (dialog.wasCanceled()) return;
        dialog.setValue(1000);
        if (path.isEmpty()) {
            QMessageBox::warning(this,"Staging verification","The staged file is missing, changed, or failed the recorded size or checksum check.");
            return;
        }
        if (importResource && importResource(path,queue.format(job.id),job)) queue.markImported(job.id);
    });
    connect(studyButton,&QAction::triggered,this,[this] {
        const auto job=selected();
        if (job.state=="Completed" && saveResource) saveResource(job);
    });
    detail=new QLabel;
    detail->hide();
    auto *showDetails=menu->addAction("Show transfer details");
    showDetails->setCheckable(true);
    connect(showDetails,&QAction::toggled,detail,&QLabel::setVisible);
    detail->setTextFormat(Qt::PlainText);
    detail->setWordWrap(true);
    layout->addWidget(detail);

    connect(addUrl,&QAction::triggered,this,[this] { queueUrl(); });
    connect(addLocal,&QAction::triggered,this,[this] {
        const auto file=QFileDialog::getOpenFileName(this,"Select a file to copy into staging");
        if (!file.isEmpty() && queue.addLocal(file).isEmpty())
            QMessageBox::warning(this,"Downloads","Unable to stage the local source.");
    });
    connect(startButton,&QPushButton::clicked,this,[this] {
        const auto j=selected();
        if (j.id.isEmpty() || queue.start(j.id)) return;
        if (j.protocol=="HTTP" || j.protocol=="HTTPS" || j.protocol=="FTP" || j.protocol=="FTPS") {
            const auto source=promptUrl(this);
            if (!source.isEmpty() && !queue.start(j.id,source))
                QMessageBox::warning(this,"Downloads","The source must match the saved origin.");
        } else if (j.protocol == "Local") {
            const auto path = QFileDialog::getOpenFileName(this, tr("Reselect the local source for %1").arg(j.name));
            if (!path.isEmpty() && !queue.start(j.id,QUrl::fromLocalFile(path)))
                QMessageBox::warning(this, tr("Downloads"), tr("Choose a readable local file named %1.").arg(j.name));
        } else QMessageBox::information(this,"Downloads",j.protocol=="SFTP" ? "Reconnect and select the remote file again." : j.protocol=="NNTP" ? "Read the Usenet article again and review its attachment." : "Select the source again to retry.");
    });
    connect(cancelButton,&QPushButton::clicked,this,[this] { queue.cancel(selected().id); });
    connect(priorityButton,&QAction::triggered,this,[this] { queue.moveEarlier(selected().id); });
    connect(removeButton,&QAction::triggered,this,[this] {
        if (QMessageBox::question(this,"Remove transfer record","Remove the record and keep any staged file?",
                QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes) queue.remove(selected().id);
    });
    connect(folderButton,&QAction::triggered,this,[this] {
        const auto j=selected();
        if (j.state=="Completed") QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(queue.destination(j.id)).absolutePath()));
    });
    redraw.setSingleShot(true);
    redraw.setInterval(100);
    connect(&redraw,&QTimer::timeout,this,&DownloadsWorkspace::refresh);
    connect(&queue,&TransferQueue::changed,this,[this] { if (!redraw.isActive()) redraw.start(); });
    connect(filter,&QComboBox::currentIndexChanged,this,&DownloadsWorkspace::refresh);
    connect(table,&QTableWidget::itemSelectionChanged,this,&DownloadsWorkspace::selection);
    refresh();
}

TransferJob DownloadsWorkspace::selected() const {
    const auto *item=table->item(table->currentRow(),0);
    if (item) for (const auto &job:queue.jobs())
        if (job.id==item->data(Qt::UserRole).toString()) return job;
    return {};
}

void DownloadsWorkspace::refresh() {
    const auto id=selected().id;
    {
        const QSignalBlocker blocker(table);
        table->setRowCount(0);
        for (const auto &job:queue.jobs()) {
            const bool active=job.state=="Connecting" || job.state=="Transferring";
            if ((filter->currentIndex()==1 && !active) ||
                (filter->currentIndex()>1 && filter->currentIndex()<5 && filter->currentText()!=job.state)) continue;
            if (filter->currentIndex()==5) {
                if (job.state!="Completed" || job.imported) continue;
                const auto kind=queue.format(job.id);
                if (kind!="Testament text pack" && kind!="Gallery image" && kind!="Media recording" &&
                    !(isReviewedGlossaryDigest(job.digest) || job.digest == reviewedScriptureDigest())) continue;
            }
            const int row=table->rowCount();
            table->insertRow(row);
            const auto size=QString("%1 / %2").arg(job.received).arg(job.total<0?"?":QString::number(job.total));
            const auto rate=queue.transferRate(job.id);
            const auto speed=rate>0 ? QString("%1 KiB/s").arg(rate/1024) : QString{};
            const QStringList columns{job.name,job.source,job.protocol,job.imported ? "Imported" : job.state,size,speed};
            for (int col=0;col<columns.size();++col) table->setItem(row,col,new QTableWidgetItem(columns.at(col)));
            table->item(row,0)->setData(Qt::UserRole,job.id);
            if (id==job.id) table->setCurrentCell(row,0);
        }
        if (table->currentRow()<0 && table->rowCount()) table->setCurrentCell(0,0);
    }
    selection();
}

void DownloadsWorkspace::selection() {
    const auto job=selected();
    const bool valid=!job.id.isEmpty(), active=job.state=="Connecting" || job.state=="Transferring";
    startButton->setEnabled(valid && !active && job.state!="Completed" && job.protocol!="XDCC");
    cancelButton->setEnabled(active || job.state=="Queued" || job.state=="Awaiting remote offer");
    removeButton->setEnabled(valid && !active);
    priorityButton->setEnabled(valid && !active && job.state=="Queued");
    folderButton->setEnabled(job.state=="Completed");
    const auto format=job.state=="Completed" ? queue.format(job.id) : QString{};
    importButton->setEnabled(!job.imported && (format=="Testament text pack" || format=="Gallery image" || format=="Media recording" ||
                            (job.state=="Completed" && (isReviewedGlossaryDigest(job.digest) || job.digest == reviewedScriptureDigest()))));
    studyButton->setEnabled(job.state=="Completed");
    pauseButton->setVisible(queue.canPause(job.id));
    discardButton->setVisible(!active && queue.hasPartial(job.id));
    startButton->setText(queue.hasPartial(job.id) ? (queue.isNewsStream(job.id) ? "Retry remaining" : "Resume / Retry") : "Start / Retry");
    detail->setText(!valid ? "Add a URL or select a local file, then start the transfer."
        : QString("%1 • %2 • %3 attempts\n%4%5\n%6").arg(job.state,job.source).arg(job.attempts)
          .arg(job.error.isEmpty()?job.note:job.error,job.digest.isEmpty()?QString{}:QString("\nSHA-256 %1 • Publisher authenticity unverified").arg(job.digest),format));
}

bool DownloadsWorkspace::openJob(const QString &id) {
    if (auto *tabs=findChild<QTabBar *>("downloadsSections")) tabs->setCurrentIndex(0);
    filter->setCurrentIndex(0);
    refresh();
    for (int row=0;row<table->rowCount();++row) if (table->item(row,0)->data(Qt::UserRole).toString()==id) {
        table->setCurrentCell(row,0);
        return true;
    }
    return false;
}

bool DownloadsWorkspace::queueUrl() {
    const auto source=promptUrl(window());
    if (source.isEmpty()) return false;
    bool approved=false;
    const auto digest=QInputDialog::getText(window(),"Expected SHA-256","Independent SHA-256 (optional)",
                                            QLineEdit::Normal,{},&approved).trimmed().toLower();
    if (!approved) return false;
    const bool remember=TransferQueue::mayRememberUrl(source) &&
        QMessageBox::question(window(),"Remember source URL?",
            "Save this URL for manual restart or resume? Keep it session-only if the path contains secrets or expires.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes;
    const auto id=queue.addUrl(source,digest,remember);
    if (id.isEmpty()) {
        QMessageBox::warning(window(),"Downloads","Could not save the job. Check the SHA-256 and staging access.");
        return false;
    }
    openJob(id);
    return true;
}
