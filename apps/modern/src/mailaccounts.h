#pragma once
#include "mailtransport.h"

class QWidget;

struct MailAccount {
    QString id, label, address, login, signature;
    QStringList folders;
    MailEndpoint imap, smtp;
};

bool distinctMailFolders(const QStringList &folders);
QList<MailAccount> savedMailAccounts();
bool editMailAccount(QWidget *parent, MailAccount account);
void configureMailOAuth(QWidget *parent, const MailAccount &account);
bool enterMailCredential(QWidget *parent, MailEndpoint &endpoint, const QString &login,
                         const QString &accountId, const QString &protocol);
