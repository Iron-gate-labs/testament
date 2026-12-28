#pragma once
#include "networkdirectory.h"
#include <QWidget>

class QComboBox;

class EndpointDirectory : public QWidget {
public:
    enum class Service { Irc, Telnet, Usenet, Ssh, Sftp };
    EndpointDirectory(QString key, bool irc, QWidget *parent);
    EndpointDirectory(QString key, Service service, QWidget *parent);
    NetworkEntry selected() const;
    QComboBox *selector() const { return choices; }
    QString communityId() const;
    void reloadLocalEntries();
    bool selectEndpoint(const QString &host, int port, bool tls);
private:
    QString key;
    Service service;
    QList<NetworkEntry> entries;
    QComboBox *choices;
    QList<NetworkEntry> suggestions;
    void refresh(int index);
    void edit(bool create, const NetworkEntry &seed = {});
};
