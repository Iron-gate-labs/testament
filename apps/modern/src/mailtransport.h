#pragma once
#include <QMap>
#include <QByteArray>
#include <QStringList>
#include <QSet>
#include <atomic>

struct MailEndpoint {
    QString host;
    int port = 0;
    bool startTls = false;
    QByteArray login, secret;
    bool oauthBearer = false;
};

struct ImapCursor {
    quint32 validity = 0, lastUid = 0;
};

struct ImapMessage {
    quint32 uid = 0;
    bool seen = false, flagged = false;
    QByteArray raw;
};

struct ImapFlagChange {
    quint32 uid = 0;
    bool flagged = false;
    bool enabled = false;
};

struct ImapBatch {
    quint32 validity = 0;
    QList<ImapMessage> messages;
    QList<ImapMessage> flagUpdates;
    QList<ImapFlagChange> confirmedChanges;
    QSet<quint32> inventory;
    bool more = false, searched = false;
    QString error;
};

enum class ImapEditOutcome { Blocked, Accepted, Uncertain };

struct ImapEditResult {
    ImapEditOutcome outcome = ImapEditOutcome::Blocked;
    QString message;
};

ImapEditResult editImapMessage(MailEndpoint endpoint, const QString &source, const QString &destination,
                               quint32 validity, quint32 uid, const std::atomic_bool *stop = nullptr,
                               const QByteArray &ca = {});

ImapEditResult modifyImapMailbox(MailEndpoint endpoint, const QString &source, const QString &destination,
                                  const std::atomic_bool *stop = nullptr, const QByteArray &ca = {});

// Mailbox names are stored in modified UTF-7 (see imapmailbox.h); use ImapMailbox::display for people.
struct ImapFolders {
    QStringList names;
    QString error;
    bool utf8 = false;      // The server confirmed ENABLE UTF8=ACCEPT for the listing.
    int unsupported = 0;    // Listed names Testament cannot represent safely.
    QMap<QString,QStringList> specialUse;
    // Roles suggested from common folder names because the server advertised no flag for them.
    QStringList nameSuggestedRoles;
};

// Suggests drafts, sent, trash, junk and archive roles from conventional (including localized)
// folder names. Only unambiguous matches are returned; nothing is mapped automatically.
QMap<QString,QStringList> suggestMailboxRoles(const QStringList &storedNames);

ImapFolders discoverImapFolders(MailEndpoint endpoint, const std::atomic_bool *stop = nullptr,
                                const QByteArray &ca = {});
bool validMailAddress(const QString &address);
struct ImapIdleResult {
    bool supported = false;
    bool changed = false;
    QString error;
};

ImapIdleResult waitImapIdle(MailEndpoint endpoint, const QString &folder, int timeoutMs,
                            const std::atomic_bool *stop = nullptr, const QByteArray &ca = {});

ImapBatch readImap(MailEndpoint endpoint, const QString &folder, const std::atomic_bool *stop = nullptr,
                   const QByteArray &ca = {}, ImapCursor cursor = {},
                   const QList<ImapFlagChange> &changes = {});
QString submitSmtp(MailEndpoint endpoint, const QString &from, const QStringList &to, const QByteArray &message,
                   const std::atomic_bool *stop = nullptr, const QByteArray &ca = {});

bool validImapMailbox(const QString &folder);
