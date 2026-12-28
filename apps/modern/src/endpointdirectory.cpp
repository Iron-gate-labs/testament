#include "communitydirectory.h"
#include <QJsonObject>
#include <QMenu>
#include <QToolButton>
#include "endpointdirectory.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

EndpointDirectory::EndpointDirectory(QString storage, bool isIrc, QWidget *parent)
    : EndpointDirectory(std::move(storage), isIrc ? Service::Irc : Service::Telnet, parent) {}

EndpointDirectory::EndpointDirectory(QString storage, Service mode, QWidget *parent)
    : QWidget(parent), key(std::move(storage)), service(mode),
      entries(readNetworkDirectory(QSettings().value(key).toByteArray())) {
    auto *layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    choices=new QComboBox;
    choices->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    choices->setAccessibleName(service == Service::Irc ? "IRC network directory" :
        service == Service::Usenet ? "Usenet server directory" : service == Service::Sftp ? "SFTP server directory" : service == Service::Ssh ? "SSH board directory" : "BBS directory");
    auto *row=new QHBoxLayout;
    row->addWidget(choices,1);
    auto *manage=new QToolButton;
    manage->setText("Manage");
    manage->setPopupMode(QToolButton::InstantPopup);
    auto *menu=new QMenu(manage);
    manage->setMenu(menu);
    row->addWidget(manage);
    layout->addLayout(row);
    auto *add=menu->addAction("Add local endpoint…");
    auto *editButton=menu->addAction("Edit local endpoint…");
    auto *remove=menu->addAction("Remove local endpoint…");
    auto *shared=menu->addAction("Shared directory…");
    connect(menu,&QMenu::aboutToShow,this,[this,editButton,remove] {
        const int i=choices->currentIndex();
        editButton->setEnabled(i>=0 && i<entries.size());
        remove->setEnabled(editButton->isEnabled());
    });
    connect(shared,&QAction::triggered,this,[this] {
        const auto id=communityId();
        const int previous=choices->currentIndex();
        showCommunityDirectory(this);
        refresh(previous<entries.size() ? previous : -1);
        if (!id.isEmpty()) choices->setCurrentIndex(choices->findData(id));
    });
    connect(choices,&QComboBox::currentIndexChanged,this,[this]{
        choices->setToolTip(choices->currentData(Qt::ToolTipRole).toString());
    });
    connect(add,&QAction::triggered,this,[this]{edit(true);});
    connect(editButton,&QAction::triggered,this,[this]{edit(false);});
    connect(remove,&QAction::triggered,this,[this]{
        const int i=choices->currentIndex();
        if (i<0 || i>=entries.size() || QMessageBox::question(this,"Remove entry","Remove the selected local directory entry?",
                QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        entries.removeAt(i); QSettings().setValue(key,writeNetworkDirectory(entries));
        refresh(qMin(i,int(entries.size())-1));
    });
    refresh(entries.isEmpty() ? -1 : 0);
}

NetworkEntry EndpointDirectory::selected() const
{
    const int i=choices->currentIndex();
    return i<entries.size() ? entries.value(i) : suggestions.value(i-entries.size());
}

QString EndpointDirectory::communityId() const { return choices->currentData().toString(); }

bool EndpointDirectory::selectEndpoint(const QString &host, int port, bool tls) {
    for (int row = 0; row < entries.size() + suggestions.size(); ++row) {
        const auto entry = row < entries.size() ? entries.at(row) : suggestions.at(row - entries.size());
        if (entry.host.compare(host, Qt::CaseInsensitive) != 0 || entry.port != port || entry.tls != tls) continue;
        choices->setCurrentIndex(row);
        return true;
    }
    return false;
}

void EndpointDirectory::reloadLocalEntries() {
    const auto stored = QSettings().value(key).toByteArray();
    if (writeNetworkDirectory(entries) == writeNetworkDirectory(readNetworkDirectory(stored))) return;
    const auto old = selected();
    const auto shared = communityId();
    entries = readNetworkDirectory(stored);
    int selectedIndex = -1;
    for (int index = 0; index < entries.size(); ++index) {
        const auto &entry = entries.at(index);
        if (entry.name == old.name && entry.host == old.host && entry.port == old.port) selectedIndex = index;
    }
    refresh(selectedIndex);
    if (!shared.isEmpty()) choices->setCurrentIndex(choices->findData(shared));
}

void EndpointDirectory::refresh(int index)
{
    choices->clear();
    suggestions.clear();
    for (const auto &entry : entries) choices->addItem(entry.name);
    const auto protocol = service==Service::Irc ? "IRC" : service==Service::Usenet ? "Usenet" :
        service==Service::Telnet ? "Telnet" : service==Service::Ssh ? "SSH" : "SFTP";
    for (const auto &value : communityEntries(protocol)) {
        const auto row=value.toObject();
        const auto id=row.value("id").toString();
        const auto target=row.value("target").toString();
        auto host=row.value("host").toString();
        const int port=row.value("port").toInt();
        const auto status=row.value("status").toString();
        const auto notes=row.value("notes").toString();
        if ((service==Service::Irc && target.startsWith('#') && !host.isEmpty() && !id.startsWith("jesus-chat-")) ||
            (service==Service::Usenet && !target.isEmpty()))
            continue;
        const auto security=row.value("security").toString();
        const bool tls=service==Service::Telnet ? false : security!="Plaintext";
        const bool supported=communityEntryConnectable(row);
        bool duplicate=false;
        for (const auto &local : entries)
            if (!host.isEmpty() && local.host.compare(host,Qt::CaseInsensitive)==0 && local.port==port)
                duplicate=true;
        if (duplicate) continue;
        if (!supported) host.clear();
        QStringList alternates;
        if (supported)
            for (const auto &item : row.value("alternates").toArray()) alternates.append(item.toString());
        const auto name=row.value("name").toString();
        suggestions.append({name,host,{},{},{},notes,port,tls,alternates,{}});
        choices->addItem((row.value("favorite").toBool() ? "★ " : "")+name+" · "+communityStatusLabel(status)+
                         (supported && !tls ? " · unencrypted" : ""),id);
        QStringList tip{status};
        if (!supported) tip << communityConnectability(row);
        for (const auto &field : {"authentication","access","limitations"})
            if (!row.value(field).toString().isEmpty()) tip << row.value(field).toString();
        if (!notes.isEmpty()) tip << notes;
        tip << row.value("source").toString();
        choices->setItemData(choices->count()-1,tip.join('\n'),Qt::ToolTipRole);
    }
    choices->setPlaceholderText("Select a destination");
    choices->setCurrentIndex(index);
}

void EndpointDirectory::edit(bool create, const NetworkEntry &seed) {
    const int index=choices->currentIndex();
    if ((!create && (index<0 || index>=entries.size())) || (create && entries.size()>=64)) return;
    auto current=create ? seed : entries.at(index);
    const bool irc = service == Service::Irc;
    const bool ssh = service == Service::Ssh || service == Service::Sftp;
    const bool telnet = service == Service::Telnet;
    if (create && ssh) current.port=22;
    if (create && telnet) {current.port=23;current.tls=false;}
    if (create && service == Service::Usenet) current.port=563;
    QDialog dialog(this);
    dialog.setWindowTitle(create ? "Add directory entry" : "Edit directory entry");
    auto *form=new QFormLayout(&dialog);
    auto line=[&](const QString &label,const QString &text,int max){
        auto *field=new QLineEdit(text);field->setMaxLength(max);form->addRow(label,field);return field;
    };
    auto *name=line("Name",current.name,100);
    auto *host=line("Hostname or IP",current.host,253);
    auto *port=new QSpinBox;port->setRange(1,65535);port->setValue(current.port);form->addRow("Port",port);
    auto *tls=new QCheckBox("Verify TLS certificate");tls->setChecked(current.tls);
    auto *nick=irc ? line("Nickname",current.nickname,100) : nullptr;
    auto *user=irc || ssh ? line("Username",current.username,100) : nullptr;
    auto *real=irc ? line("Real name",current.realName,150) : nullptr;
    auto *alternateNicks=irc ? line("Alternate nicknames",current.alternateNicknames.join(' '),130) : nullptr;
    if (alternateNicks) alternateNicks->setPlaceholderText("Optional, separated by spaces");
    auto *alternateServers=irc ? line("Alternate servers",current.alternates.join(' '),900) : nullptr;
    if (alternateServers) alternateServers->setPlaceholderText("Optional host:port entries, separated by spaces");
    if (!telnet && !ssh) form->addRow("Security",tls); else tls->setParent(&dialog);
    auto *notes=line("Local notes",current.notes,500);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        current={name->text().trimmed(),host->text().trimmed(),nick?nick->text():QString{},
                 user?user->text():QString{},real?real->text():QString{},notes->text(),port->value(),ssh || (!telnet&&tls->isChecked())};
        if (alternateNicks) current.alternateNicknames=alternateNicks->text().split(' ',Qt::SkipEmptyParts).mid(0,4);
        if (alternateServers) {
            const auto parts=alternateServers->text().split(' ',Qt::SkipEmptyParts);
            const auto parsed=parseAlternateEndpoints(parts,current.port);
            if (parsed.size()!=parts.size() && parts.size()<=7) {
                QMessageBox::warning(&dialog,"Directory","Enter alternate servers as host:port, separated by spaces.");
                return;
            }
            current.alternates.clear();
            for (const auto &[alternateHost,alternatePort] : parsed)
                current.alternates.append((alternateHost.contains(':') ? "["+alternateHost+"]" : alternateHost)+":"+QString::number(alternatePort));
        }
        if (!usableEndpoint(current)) { QMessageBox::warning(&dialog,"Directory","Enter a name and valid hostname or IP."); return; }
        dialog.accept();
    });
    if (dialog.exec()!=QDialog::Accepted) return;
    if (create) {entries.append(current);refresh(entries.size()-1);}
    else {entries[index]=current;refresh(index);}
    QSettings().setValue(key,writeNetworkDirectory(entries));
}
