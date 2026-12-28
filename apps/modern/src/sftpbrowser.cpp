#include "sftpbrowser.h"
#include "endpointdirectory.h"
#include "transferqueue.h"

#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

void showSftpBrowser(QWidget *parent,TransferQueue &queue) {
    if (auto *existing=parent->findChild<QDialog *>("sftpBrowser",Qt::FindDirectChildrenOnly)) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    auto *dialog=new QDialog(parent);
    dialog->setObjectName("sftpBrowser");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("Browse an SFTP server");
    dialog->resize(520,390);
    auto &client=queue.sftpClient();
    auto *layout=new QVBoxLayout(dialog);
    auto *directory=new EndpointDirectory("downloads/sftpServers",EndpointDirectory::Service::Sftp,dialog);
    layout->addWidget(directory);
    auto *row=new QHBoxLayout;
    auto *connectButton=new QPushButton("Connect");
    auto *disconnectButton=new QPushButton("Disconnect");
    auto *up=new QPushButton("Parent folder");
    auto *download=new QPushButton("Queue selected file");
    for (auto *button : {connectButton,disconnectButton,up,download}) row->addWidget(button);
    layout->addLayout(row);
    auto *location=new QLabel;
    auto *status=new QLabel("Select a server. SFTP uses SSH host-key verification.");
    for (auto *label : {location,status}) {
        label->setTextFormat(Qt::PlainText);
        layout->addWidget(label);
    }
    status->setWordWrap(true);
    auto *entries=new QListWidget;
    layout->addWidget(entries,1);
    disconnectButton->setEnabled(false);
    up->setEnabled(false);
    download->setEnabled(false);
    QObject::connect(connectButton,&QPushButton::clicked,dialog,[&queue,directory,connectButton,disconnectButton] {
        const auto entry=directory->selected();
        const QDir settings(QFileInfo(QSettings().fileName()).absolutePath());
        if (!QDir().mkpath(settings.absolutePath())) return;
        connectButton->setEnabled(false);
        disconnectButton->setEnabled(true);
        queue.connectSftp(entry.host,entry.port,entry.username,settings.filePath("testament-bbs-known-hosts"));
    });
    QObject::connect(disconnectButton,&QPushButton::clicked,&client,&SftpClient::stop);
    QObject::connect(dialog,&QDialog::finished,dialog,[&client] { client.stop(); });
    QObject::connect(&client,&SftpClient::status,dialog,[=,&client](const QString &message,bool online) {
        status->setText(message);
        if (online && location->text().isEmpty()) client.list("/");
    });
    QObject::connect(&client,&SftpClient::disconnected,dialog,[=] {
        connectButton->setEnabled(true);
        disconnectButton->setEnabled(false);
        location->clear();
        entries->clear();
        up->setEnabled(false);
        download->setEnabled(false);
    });
    QObject::connect(&client,&SftpClient::fingerprint,dialog,[dialog,&client](const QString &fingerprint) {
        client.trust(QMessageBox::question(dialog,"Verify SFTP server",
            "Confirm this SHA-256 fingerprint with the server administrator before trusting the host.\n\n"+fingerprint,
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes);
    });
    QObject::connect(&client,&SftpClient::passwordRequired,dialog,[dialog,&client] {
        bool accepted=false;
        auto password=QInputDialog::getText(dialog,"SFTP authentication","Session password",
                                            QLineEdit::Password,{},&accepted);
        client.authenticate(accepted ? password.toUtf8() : QByteArray{});
        password.fill(QChar(0));
    });
    QObject::connect(&client,&SftpClient::directoryListed,dialog,[=](const QString &path,const QStringList &folders,const QStringList &files) {
        location->setText(path);
        up->setEnabled(path!="/");
        entries->clear();
        const auto append=[entries](const QStringList &items,bool folder) {
            for (const auto &name : items) {
                auto *item=new QListWidgetItem(folder ? name+"/" : name,entries);
                item->setData(Qt::UserRole,name);
                item->setData(Qt::UserRole+1,folder);
            }
        };
        append(folders,true);
        append(files,false);
    });
    QObject::connect(entries,&QListWidget::currentItemChanged,dialog,[download](QListWidgetItem *item) {
        download->setEnabled(item && !item->data(Qt::UserRole+1).toBool());
    });
    auto selectedPath=[entries,location] {
        const auto *item=entries->currentItem();
        return item ? QDir(location->text()).filePath(item->data(Qt::UserRole).toString()) : QString{};
    };
    QObject::connect(entries,&QListWidget::itemDoubleClicked,dialog,[&client,selectedPath](QListWidgetItem *item) {
        if (item->data(Qt::UserRole+1).toBool()) client.list(selectedPath());
    });
    QObject::connect(up,&QPushButton::clicked,dialog,[&client,location] {
        const auto path=location->text();
        client.list(path.left(qMax(1,path.lastIndexOf('/'))));
    });
    QObject::connect(download,&QPushButton::clicked,dialog,[&queue,selectedPath,status] {
        const auto id=queue.addSftp(selectedPath());
        status->setText(!id.isEmpty() && queue.start(id) ? "Transfer queued. Keep this connection open." : "Unable to queue this file.");
    });
    dialog->show();
}
