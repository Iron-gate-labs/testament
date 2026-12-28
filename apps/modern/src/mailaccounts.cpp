#include "mailaccounts.h"
#include "imapmailbox.h"
#include "ircclient.h"
#include "mailkeyring.h"
#include "mailoauth.h"
#include <QFutureWatcher>
#include <QDesktopServices>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QProgressDialog>
#include <QtConcurrentRun>
#include <memory>
#include <QCryptographicHash>
#include <QCheckBox>
#include <QComboBox>
#include <QSet>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QLabel>
#include <QRegularExpression>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSettings>
#include <QSpinBox>
#include <QUuid>

namespace {
QByteArray refreshIdentity(const QString &account, const QString &provider, const QString &login, const QString &client) {
    const auto binding = QString("oauth-refresh\n%1\n%2\n%3\n%4").arg(account, provider, login, client);
    return QCryptographicHash::hash(binding.toUtf8(), QCryptographicHash::Sha256).toHex();
}

QByteArray awaitConsent(QWidget *parent, QTcpServer &server, const MailOAuthConsent &consent) {
    QProgressDialog waiting(QObject::tr("Complete consent in your browser."), QObject::tr("Cancel"), 0, 0, parent);
    waiting.setWindowModality(Qt::WindowModal);
    waiting.setMinimumDuration(0);
    QByteArray code;
    QObject::connect(&server, &QTcpServer::newConnection, &waiting, [&] {
        while (auto *socket = server.nextPendingConnection()) {
            socket->setReadBufferSize(12288);
            QTimer::singleShot(3000, socket, &QTcpSocket::abort);
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            const auto read = [&, socket] {
                const auto request = socket->peek(12288);
                const auto end = request.indexOf("\r\n\r\n");
                if (end < 0 && request.size() < 12288) return;
                socket->readAll();
                const auto headers = end < 0 ? QList<QByteArray>{} : request.left(end).split('\n');
                const auto line = headers.value(0).trimmed().split(' ');
                const auto expectedHost = "127.0.0.1:" + QByteArray::number(consent.redirect.port());
                int hostCount = 0;
                bool expected = false;
                for (qsizetype i = 1; i < headers.size(); ++i) {
                    const auto header = headers.at(i);
                    const auto colon = header.indexOf(':');
                    if (colon < 0 || header.left(colon).toLower() != "host") continue;
                    ++hostCount;
                    expected = header.mid(colon + 1).trimmed() == expectedHost;
                }
                if (code.isEmpty() && expected && hostCount == 1 && line.size() == 3 && line.at(0) == "GET" &&
                    (line.at(2) == "HTTP/1.1" || line.at(2) == "HTTP/1.0"))
                    code = mailConsentCode(consent, line.at(1));
                const QByteArray text = code.isEmpty() ? "Invalid or declined consent callback." :
                                                         "Consent received. Return to Testament.";
                socket->write((code.isEmpty() ? "HTTP/1.1 400 Bad Request\r\n" : "HTTP/1.1 200 OK\r\n") +
                    QByteArray("Connection: close\r\nContent-Type: text/plain\r\nCache-Control: no-store\r\n"
                               "Referrer-Policy: no-referrer\r\nContent-Length: ") +
                    QByteArray::number(text.size()) + "\r\n\r\n" + text);
                socket->disconnectFromHost();
                if (!code.isEmpty()) waiting.accept();
            };
            QObject::connect(socket, &QTcpSocket::readyRead, &waiting, read);
            if (socket->bytesAvailable()) read();
        }
    });
    QTimer::singleShot(180000, &waiting, &QDialog::reject);
    if (!QDesktopServices::openUrl(consent.authorization)) return {};
    if (code.isEmpty()) waiting.exec();
    server.close();
    return code;
}

bool authorizeConnection(QWidget *parent, const MailOAuthProvider &provider, const QString &accountId,
                         const QString &login, MailEndpoint &endpoint) {
    QSettings settings;
    const auto key = "mail/oauthClients/" + accountId + '/' + provider.name;
    bool ok = false;
    const auto client = QInputDialog::getText(parent, QObject::tr("OAuth2 browser consent"),
        QObject::tr("Enter the registered desktop client ID. Its redirect must permit a loopback port."),
        QLineEdit::Normal, settings.value(key).toString(), &ok).trimmed();
    if (!ok || client.isEmpty()) return false;
    auto secret = QInputDialog::getText(parent, QObject::tr("OAuth2 client secret"),
        QObject::tr("Enter the client secret only if your registered desktop application requires it."),
        QLineEdit::Password, {}, &ok);
    if (!ok) return false;
    QTcpServer server;
    server.setMaxPendingConnections(4);
    const bool listening = server.listen(QHostAddress::LocalHost, 0);
    auto consent = listening ? prepareMailConsent(provider, client, server.serverPort(), login) : MailOAuthConsent{};
    if (consent.authorization.isEmpty()) {
        secret.fill(QChar::Null);
        QMessageBox::information(parent, QObject::tr("OAuth2"), QObject::tr("Check the client ID and local callback availability."));
        return false;
    }
    auto code = awaitConsent(parent, server, consent);
    if (code.isEmpty()) {
        secret.fill(QChar::Null);
        return false;
    }
    auto cancel = std::make_shared<std::atomic_bool>(false);
    QProgressDialog progress(QObject::tr("Exchanging the authorization code…"), QObject::tr("Cancel"), 0, 0, parent);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    QFutureWatcher<MailOAuthTokens> watcher;
    QObject::connect(&watcher, &QFutureWatcher<MailOAuthTokens>::finished, &progress, &QDialog::accept);
    QObject::connect(&progress, &QProgressDialog::canceled, &progress, [cancel] { cancel->store(true); });
    watcher.setFuture(QtConcurrent::run([provider, client, code, consent, secret = secret.toUtf8(), cancel]() mutable {
        return exchangeMailAuthorizationCode(provider.tokenEndpoint, client.toUtf8(), std::move(secret),
                                             std::move(code), consent, cancel.get());
    }));
    code.fill('\0');
    consent.verifier.fill('\0');
    secret.fill(QChar::Null);
    if (!watcher.isFinished()) progress.exec();
    if (!watcher.isFinished() || cancel->load()) { cancel->store(true); return false; }
    auto tokens = watcher.result();
    if (tokens.access.isEmpty()) {
        QMessageBox::information(parent, QObject::tr("OAuth2"), tokens.error);
        return false;
    }
    settings.setValue(key, client);
    if (!tokens.rotatedRefresh.isEmpty() && mailKeyringAvailable() &&
        QMessageBox::question(parent, QObject::tr("OAuth2"),
            QObject::tr("Save the refresh token in the desktop keyring for this account and client?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes &&
        !saveMailPassword(parent, refreshIdentity(accountId, provider.name, login, client), tokens.rotatedRefresh))
        QMessageBox::information(parent, QObject::tr("OAuth2"), QObject::tr("The keyring did not save the token."));
    tokens.rotatedRefresh.fill('\0');
    endpoint.oauthBearer = true;
    endpoint.secret = std::move(tokens.access);
    return true;
}

bool refreshForConnection(QWidget *parent, const MailOAuthProvider &provider,
                          const QString &accountId, const QString &login, MailEndpoint &endpoint) {
    QSettings settings;
    const auto key = "mail/oauthClients/" + accountId + '/' + provider.name;
    bool ok = false;
    const auto client = QInputDialog::getText(parent, QObject::tr("OAuth2 application"),
        QObject::tr("Enter the client ID for your authorized %1 application.").arg(provider.name),
        QLineEdit::Normal, settings.value(key).toString(), &ok).trimmed();
    if (!ok || client.isEmpty()) return false;
    const auto identity = refreshIdentity(accountId, provider.name, login, client);
    QByteArray refresh;
    bool remember = false;
    if (mailKeyringAvailable()) {
        const auto choice = QInputDialog::getItem(parent, QObject::tr("OAuth2 refresh token"), QObject::tr("Credential source"),
            {"Desktop keyring", "Enter and save in desktop keyring", "Enter for this request"}, 0, false, &ok);
        if (!ok) return false;
        remember = choice != "Enter for this request";
        if (choice == "Desktop keyring") {
            refresh = readMailPassword(parent, identity);
            if (refresh.isEmpty()) {
                QMessageBox::information(parent, QObject::tr("OAuth2"), QObject::tr("No refresh token was available for this client and account."));
                return false;
            }
        }
    }
    if (refresh.isEmpty()) {
        auto token = QInputDialog::getText(parent, QObject::tr("OAuth2 refresh token"),
            QObject::tr("Enter a refresh token obtained through provider consent for this client ID."), QLineEdit::Password, {}, &ok);
        if (!ok || token.isEmpty()) return false;
        refresh = token.toUtf8();
        token.fill(QChar::Null);
    }
    auto secret = QInputDialog::getText(parent, QObject::tr("OAuth2 client secret"),
        QObject::tr("Enter the client secret if this provider application requires one."), QLineEdit::Password, {}, &ok);
    if (!ok) return false;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    QProgressDialog progress(QObject::tr("Exchanging the refresh token with %1…").arg(provider.name),
                             QObject::tr("Cancel"), 0, 0, parent);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    QFutureWatcher<MailOAuthTokens> watcher;
    QObject::connect(&watcher, &QFutureWatcher<MailOAuthTokens>::finished, &progress, &QDialog::accept);
    QObject::connect(&progress, &QProgressDialog::canceled, &progress, [cancel] { cancel->store(true); });
    watcher.setFuture(QtConcurrent::run([provider, client, clientSecret = secret.toUtf8(), refresh, cancel]() mutable {
        return exchangeMailRefreshToken(provider.tokenEndpoint, client.toUtf8(), std::move(clientSecret), refresh, cancel.get());
    }));
    secret.fill(QChar::Null);
    if (!watcher.isFinished()) progress.exec();
    if (!watcher.isFinished() || cancel->load()) {
        cancel->store(true);
        refresh.fill('\0');
        return false;
    }
    auto tokens = watcher.result();
    if (tokens.access.isEmpty()) {
        refresh.fill('\0');
        QMessageBox::information(parent, QObject::tr("OAuth2 refresh"), tokens.error);
        return false;
    }
    settings.setValue(key, client);
    if (remember && !saveMailPassword(parent, identity, tokens.rotatedRefresh.isEmpty() ? refresh : tokens.rotatedRefresh))
        QMessageBox::information(parent, QObject::tr("OAuth2 refresh"), QObject::tr("The keyring could not save the refresh token."));
    else if (!remember && !tokens.rotatedRefresh.isEmpty())
        QMessageBox::information(parent, QObject::tr("OAuth2 refresh"), QObject::tr("The provider rotated the refresh token. Obtain a new token before the next refresh."));
    refresh.fill('\0');
    tokens.rotatedRefresh.fill('\0');
    endpoint.oauthBearer = true;
    endpoint.secret = std::move(tokens.access);
    return true;
}

const QStringList folderLabels{"Inbox", "Drafts", "Archive", "Trash", "Outbox", "Sent", "Junk"};
}

bool distinctMailFolders(const QStringList &folders) {
    QSet<QString> used;
    for (auto name : folders) {
        name = name.trimmed();
        if (name.isEmpty()) continue;
        if (name.compare("INBOX", Qt::CaseInsensitive) == 0) name = "INBOX";
        if (used.contains(name)) return false;
        used.insert(name);
    }
    return true;
}

QList<MailAccount> savedMailAccounts() {
    QSettings settings;
    settings.beginGroup("mail/accounts");
    QList<MailAccount> accounts;
    for (const auto &id : settings.childGroups()) {
        if (QUuid(id).isNull()) continue;
        settings.beginGroup(id);
        MailAccount account;
        account.id = id;
        account.label = settings.value("label").toString();
        account.address = settings.value("address").toString();
        account.login = settings.value("login").toString();
        account.signature = settings.value("signature").toString();
        account.folders = settings.value("folders").toStringList();
        account.imap.host = settings.value("imapHost").toString();
        account.imap.port = settings.value("imapPort", 993).toInt();
        account.imap.startTls = settings.value("imapStartTls").toBool();
        account.smtp.host = settings.value("smtpHost").toString();
        account.smtp.port = settings.value("smtpPort", 465).toInt();
        account.smtp.startTls = settings.value("smtpStartTls").toBool();
        accounts.append(account);
        settings.endGroup();
    }
    return accounts;
}

bool editMailAccount(QWidget *parent, MailAccount account) {
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Mail account"));
    auto *form = new QFormLayout(&dialog);
    const auto line = [form](const QString &label, const QString &value) {
        auto *field = new QLineEdit(value);
        field->setMaxLength(253);
        form->addRow(label, field);
        return field;
    };
    auto *name = line("Account name", account.label);
    auto *address = line("Email address", account.address);
    auto *login = line("Server username", account.login);
    struct Fields { QLineEdit *host; QSpinBox *port; QCheckBox *tls; };
    const auto endpoint = [&](const QString &label, const MailEndpoint &saved, int port) {
        auto *host = line(label + " server", saved.host);
        auto *socket = new QSpinBox;
        socket->setRange(1, 65535);
        socket->setValue(saved.port ? saved.port : port);
        form->addRow(label + " port", socket);
        auto *tls = new QCheckBox("Require STARTTLS");
        tls->setToolTip("When cleared, this account uses TLS from the start of the connection.");
        tls->setChecked(saved.startTls);
        form->addRow(label + " encryption", tls);
        return Fields{host, socket, tls};
    };
    auto imap = endpoint("IMAP", account.imap, 993);
    auto smtp = endpoint("SMTP", account.smtp, 465);
    if (account.id.isEmpty()) {
        auto *preset = new QComboBox;
        preset->addItems({"Manual provider settings", "Gmail", "Outlook.com"});
        form->insertRow(0, "Provider preset", preset);
        QObject::connect(preset, &QComboBox::activated, &dialog, [=](int chosen) {
            if (!chosen) return;
            const bool gmail = chosen == 1;
            imap.host->setText(gmail ? "imap.gmail.com" : "outlook.office365.com");
            imap.port->setValue(993);
            imap.tls->setChecked(false);
            smtp.host->setText(gmail ? "smtp.gmail.com" : "smtp-mail.outlook.com");
            smtp.port->setValue(gmail ? 465 : 587);
            smtp.tls->setChecked(!gmail);
        });
    }
    QList<QLineEdit *> mappings;
    for (int i = 0; i < folderLabels.size(); ++i) {
        if (i == 4) continue;
        mappings.append(line(folderLabels.at(i) + " server folder",
                             account.folders.isEmpty() && !i ? "INBOX" : ImapMailbox::display(account.folders.value(i))));
    }
    auto *signature = new QPlainTextEdit(account.signature);
    signature->setMaximumHeight(65);
    form->addRow("Signature", signature);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto identity = address->text().trimmed();
        const auto read = [](const Fields &field) {
            return MailEndpoint{field.host->text().trimmed(), field.port->value(), field.tls->isChecked(), {}, {}};
        };
        const auto incoming = read(imap), outgoing = read(smtp);
        if (name->text().trimmed().isEmpty() || !validMailAddress(identity) ||
            (!incoming.host.isEmpty() && !networkHostValid(incoming.host)) ||
            (!outgoing.host.isEmpty() && !networkHostValid(outgoing.host))) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), "Enter an account name, a valid address and valid server names.");
            return;
        }
        QStringList folders;
        for (int index = 0; index < mappings.size(); ++index) {
            // Unchanged fields keep their stored server identity, including legacy spellings.
            const int slot = index < 4 ? index : index + 1;
            const auto typed = mappings.at(index)->text().trimmed();
            const auto original = account.folders.value(slot);
            if (!original.isEmpty() && typed == ImapMailbox::display(original)) folders.append(original);
            else if (typed.isEmpty()) folders.append(QString{});
            else {
                const auto stored = ImapMailbox::fromDisplay(typed);
                folders.append(stored.isEmpty() ? QStringLiteral("\n") : stored);
            }
        }
        folders.insert(4, QString{});
        folders.append(account.folders.mid(7));
        for (const auto &mailbox : folders) {
            if (mailbox.isEmpty() || validImapMailbox(mailbox)) continue;
            QMessageBox::warning(&dialog, dialog.windowTitle(),
                "A folder name is unsupported. Use a server folder name accepted by the current IMAP client.");
            return;
        }
        if (!distinctMailFolders(folders)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), "Map each server folder to only one local folder.");
            return;
        }
        if (account.id.isEmpty()) account.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QSettings settings;
        settings.beginGroup("mail/accounts/" + account.id);
        settings.setValue("label", name->text().trimmed());
        settings.setValue("address", identity);
        settings.setValue("login", login->text().trimmed());
        settings.setValue("signature", signature->toPlainText().left(4096));
        settings.setValue("imapHost", incoming.host);
        settings.setValue("imapPort", incoming.port);
        settings.setValue("imapStartTls", incoming.startTls);
        settings.setValue("smtpHost", outgoing.host);
        settings.setValue("smtpPort", outgoing.port);
        settings.setValue("smtpStartTls", outgoing.startTls);
        settings.setValue("folders", folders);
        settings.sync();
        if (settings.status() == QSettings::NoError) dialog.accept();
        else QMessageBox::warning(&dialog, dialog.windowTitle(), "Could not save the account settings.");
    });
    return dialog.exec() == QDialog::Accepted;
}

void configureMailOAuth(QWidget *parent, const MailAccount &account) {
    QStringList providers;
    for (const auto &provider : {mailOAuthProvider(account.imap.host, "imap"),
                                 mailOAuthProvider(account.smtp.host, "smtp")}) {
        if (!provider.name.isEmpty() && !providers.contains(provider.name)) providers.append(provider.name);
    }
    if (account.id.isEmpty() || providers.isEmpty()) {
        QMessageBox::information(parent, QObject::tr("OAuth application"),
            QObject::tr("Choose a saved account with a supported Google or Microsoft mail endpoint."));
        return;
    }
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("OAuth application"));
    auto *form = new QFormLayout(&dialog);
    auto *provider = new QComboBox;
    provider->addItems(providers);
    form->addRow(QObject::tr("Provider"), provider);
    auto *client = new QLineEdit;
    client->setMaxLength(253);
    form->addRow(QObject::tr("Authorized client ID"), client);
    auto *help = new QLabel(QObject::tr("Register and authorize the application with the provider before using refresh-token authentication. "
                                        "Testament asks for the refresh token when you connect."));
    help->setWordWrap(true);
    form->addRow(help);
    const auto key = [&] { return "mail/oauthClients/" + account.id + '/' + provider->currentText(); };
    const auto load = [&] { client->setText(QSettings().value(key()).toString()); };
    QObject::connect(provider, &QComboBox::currentIndexChanged, &dialog, load);
    load();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        static const QRegularExpression syntax(R"(^[A-Za-z0-9._:-]{1,253}\z)");
        const auto id = client->text().trimmed();
        if (!id.isEmpty() && !syntax.match(id).hasMatch()) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), QObject::tr("Enter the authorized client ID."));
            return;
        }
        QSettings settings;
        if (id.isEmpty()) settings.remove(key());
        else settings.setValue(key(), id);
        settings.sync();
        if (settings.status() == QSettings::NoError) dialog.accept();
        else QMessageBox::warning(&dialog, dialog.windowTitle(), QObject::tr("Could not save the OAuth client ID."));
    });
    dialog.resize(510, 175);
    dialog.exec();
}

bool enterMailCredential(QWidget *parent, MailEndpoint &endpoint, const QString &login,
                         const QString &accountId, const QString &protocol) {
    bool ok = false;
    QStringList modes{"Password or app password", "OAuth2 access token"};
    if (mailKeyringAvailable()) modes << "Use password from desktop keyring" << "Save password in desktop keyring";
    const auto provider = mailOAuthProvider(endpoint.host, protocol);
    const auto refreshLabel = QObject::tr("Refresh OAuth2 access token");
    const auto consentLabel = QObject::tr("Authorize in browser with OAuth2");
    if (!provider.name.isEmpty()) modes << refreshLabel << consentLabel;
    const auto kind = QInputDialog::getItem(parent, QObject::tr("Mail authentication"),
        QObject::tr("Credential for this connection"), modes, 0, false, &ok);
    if (!ok) return false;
    const auto binding = QString("%1\n%2\n%3\n%4\n%5\n%6").arg(accountId, protocol, endpoint.host.toLower())
        .arg(endpoint.port).arg(endpoint.startTls).arg(login);
    const auto identity = QCryptographicHash::hash(binding.toUtf8(), QCryptographicHash::Sha256).toHex();
    endpoint.login = login.toUtf8();
    if (kind == refreshLabel) return refreshForConnection(parent, provider, accountId, login, endpoint);
    if (kind == consentLabel) return authorizeConnection(parent, provider, accountId, login, endpoint);
    endpoint.oauthBearer = kind == modes.at(1);
    if (modes.size() > 2 && kind == modes.at(2)) {
        endpoint.secret = readMailPassword(parent, identity);
        if (endpoint.secret.isEmpty())
            QMessageBox::information(parent, QObject::tr("Desktop keyring"), QObject::tr("No saved password could be read for this endpoint."));
        return !endpoint.secret.isEmpty();
    }
    auto secret = QInputDialog::getText(parent, QObject::tr("Mail authentication"),
        QObject::tr("Credential for %1 at %2").arg(login, endpoint.host), QLineEdit::Password, {}, &ok);
    if (!ok || secret.isEmpty()) return false;
    endpoint.secret = secret.toUtf8();
    secret.fill(QChar::Null);
    if (modes.size() > 3 && kind == modes.at(3) && !saveMailPassword(parent, identity, endpoint.secret))
        QMessageBox::information(parent, QObject::tr("Desktop keyring"),
                                 QObject::tr("The keyring did not save the password. This request can use it once."));
    return true;
}
