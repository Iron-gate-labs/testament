#pragma once

#include "newsattachment.h"
#include <QSqlDatabase>
#include <QWidget>
#include <functional>
#include <atomic>
#include <memory>

#include "mailtransport.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTimer;
struct MailAccount;

class MailWorkspace final : public QWidget {
public:
    explicit MailWorkspace(QWidget *parent);
    ~MailWorkspace() override;
    int unreadInboxCount() const;
    std::function<bool(const QString &)> openScripture;
    std::function<bool(const NewsAttachment &)> acceptAttachment;
private:
    void refresh(qint64 selected = 0);
    void read(bool markSeen = false);
    void updateInboxStatus();
    void importMessage();
    void downloadPop3();
    void syncImap();
    void startImapFolder(const MailAccount &account, int folder, bool readOnly,
                         std::function<void(bool)> complete = {});
    void configureSyncSchedule();
    void syncAllImapFolders();
    void continueImapSweep();
    void stopImapSweep();
    void modifyMailbox(bool rename);
    void editServerMessage(int destinationFolder, bool resetBlocked = false);
    void browseImapFolders();
    void setMessageFlag(bool flagged, bool enabled);
    bool saveMessageFlag(qint64 id, bool flagged, bool enabled, bool &queued);
    QList<ImapFlagChange> pendingFlags(const QString &scope, quint32 validity) const;
    ImapCursor imapCursor(const QString &scope) const;
    bool commitImap(const QString &scope, const QString &account, int folder, ImapCursor expected,
                    const ImapBatch &batch, int &imported, int &detached);
    void sendDraft();
    void reviewAttachments();
    void reloadAccounts();
    void reloadFolderList(int preferred);
    bool mappingQuiescent(const QString &scope) const;
    void unmapCustomFolder();
    bool reconcileMailboxRename(const MailAccount &original, int slot, const QString &newName);
    void saveCustomMappings(const QString &id, const QStringList &mailboxes);
    QString currentAccount() const;
    int storeReceived(const QByteArray &raw, const QString &account = QStringLiteral(""), int folder = 0);
    void exportMessage();
    void compose(int reply);
    void moveMessage(int folder);
    qint64 selection() const;

    std::shared_ptr<std::atomic_bool> stopReceive;
    QString connection;
    QSqlDatabase database;
    QListWidget *folders, *messages;
    QPlainTextEdit *body;
    QLineEdit *search;
    QComboBox *accounts;
    QPushButton *send, *sync;
    bool syncingImap = false, sweepRunning = false;
    QTimer *imapSchedule = nullptr;
    QTimer *idleWatch = nullptr;
    MailEndpoint idleEndpoint;
    QString idleFolder;
    int idleFolderSlot = -1;
    bool idleSupported = true;
    void beginIdleWatch();
    void stopIdleWatch();
    MailEndpoint sweepEndpoint;
    QString sweepAccount;
    QStringList sweepMappings;
    QList<int> pendingFolders;
    int sweepMinutes = 0;
    QLabel *status, *inboxStatus;
    QPushButton *reply, *edit, *exportFile, *archive, *trash, *restore;
};
