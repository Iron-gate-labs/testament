#include "mailtransport.h"
#include "ircclient.h"
#include "imapmailbox.h"
#include <QElapsedTimer>
#include <QScopeGuard>
#include <QSslSocket>
#include <QSslError>
#include <QSslConfiguration>
#include <QSslCertificate>
#include <QRegularExpression>
#include <QUrl>
#include <curl/curl.h>
#include <algorithm>
#include <cstring>
#include <memory>

namespace {
constexpr qsizetype maxMessage = 16 * 1024 * 1024;

struct Buffer {
    QByteArray bytes;
    qsizetype offset = 0;
    qsizetype limit = maxMessage;
};

bool safeMailbox(const QString &folder) {
    // Stored names are ASCII (modified UTF-7 for international folders), so the quoted
    // command syntax never carries quotes, backslashes or wildcards.
    static const QRegularExpression syntax(R"(^[A-Za-z0-9&\[][A-Za-z0-9 _./&+\[\],-]{0,399}\z)");
    if (!syntax.match(folder).hasMatch()) return false;
    // Encoded runs must decode canonically; plain ASCII names keep their established spelling.
    if (!folder.contains('&')) return folder.size() <= 120;
    bool valid = false;
    const auto decoded = ImapMailbox::decodeUtf7(folder.toLatin1(), &valid);
    return valid && decoded.size() <= 120;
}

size_t collect(char *data, size_t size, size_t count, void *opaque) {
    auto &b = *static_cast<Buffer *>(opaque);
    if (size && count > size_t(b.limit - b.bytes.size()) / size) return 0;
    b.bytes.append(data, qsizetype(size * count));
    return size * count;
}

size_t discard(char *, size_t size, size_t count, void *) {
    return size * count;
}

size_t upload(char *data, size_t size, size_t count, void *opaque) {
    auto &b = *static_cast<Buffer *>(opaque);
    const auto n = qMin(size * count, size_t(b.bytes.size() - b.offset));
    if (n) std::memcpy(data, b.bytes.constData() + b.offset, n);
    b.offset += n;
    return n;
}

int cancelled(void *opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<const std::atomic_bool *>(opaque)->load();
}

using Request = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;

Request connectOptions(MailEndpoint &endpoint, const char *protocols, const std::atomic_bool *stop, const QByteArray &ca) {
    static const auto initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
    const auto clean = [](const QByteArray &field) {
        return !field.isEmpty() && field.size() <= 8192 &&
            std::none_of(field.cbegin(), field.cend(), [](unsigned char c) { return c < 32 || c == 127; });
    };
    Request handle(nullptr, curl_easy_cleanup);
    if (initialized != CURLE_OK || !networkHostValid(endpoint.host) ||
        endpoint.port < 1 || endpoint.port > 65535 || !clean(endpoint.login) || !clean(endpoint.secret)) return handle;
    handle.reset(curl_easy_init());
    if (!handle) return handle;
    auto *c = handle.get();
    const auto credential = endpoint.oauthBearer ? CURLOPT_XOAUTH2_BEARER : CURLOPT_PASSWORD;
    if (curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, protocols) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_USE_SSL, long(CURLUSESSL_ALL)) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_SSLVERSION, long(CURL_SSLVERSION_TLSv1_2)) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_USERNAME, endpoint.login.constData()) != CURLE_OK ||
        curl_easy_setopt(c, credential, endpoint.secret.constData()) != CURLE_OK ||
        (endpoint.oauthBearer && curl_easy_setopt(c, CURLOPT_LOGIN_OPTIONS, "AUTH=XOAUTH2") != CURLE_OK) ||
        (!ca.isEmpty() && curl_easy_setopt(c, CURLOPT_CAINFO, ca.constData()) != CURLE_OK)) handle.reset();
    endpoint.secret.fill('\0');
    if (!handle) return handle;
    curl_easy_setopt(c, CURLOPT_PROXY, "");
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 4000L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 12000L);
    if (stop) {
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, cancelled);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, const_cast<std::atomic_bool *>(stop));
    }
    return handle;
}

QUrl server(const MailEndpoint &endpoint, const QString &plain, const QString &secure) {
    QUrl url;
    url.setScheme(endpoint.startTls ? plain : secure);
    url.setHost(endpoint.host);
    url.setPort(endpoint.port);
    return url;
}


struct Capabilities {
    bool utf8Accept = false, utf8Only = false, move = false, uidplus = false;
};

Capabilities capabilities(const QByteArray &response) {
    Capabilities result;
    for (const auto &line : response.split('\n')) {
        const auto tokens = line.simplified().toUpper().split(' ');
        if (tokens.value(0) != "*" || tokens.value(1) != "CAPABILITY") continue;
        result.utf8Accept |= tokens.contains("UTF8=ACCEPT");
        result.utf8Only |= tokens.contains("UTF8=ONLY");
        result.move |= tokens.contains("MOVE");
        result.uidplus |= tokens.contains("UIDPLUS");
    }
    if (result.utf8Only) result.utf8Accept = true;
    return result;
}

bool utf8Enabled(const QByteArray &response) {
    for (const auto &line : response.split('\n')) {
        const auto tokens = line.simplified().toUpper().split(' ');
        if (tokens.value(0) == "*" && tokens.value(1) == "ENABLED" && tokens.contains("UTF8=ACCEPT")) return true;
    }
    return false;
}

// Parses LIST responses, including quoted names and literals, into (attributes, mailbox bytes).
QList<QPair<QString, QByteArray>> listRows(const QByteArray &bytes) {
    QList<QPair<QString, QByteArray>> rows;
    static const QRegularExpression head(
        R"list(^\* LIST \(([^)]{0,2048})\) (?:NIL|"[^"\r\n]{0,8}") )list", QRegularExpression::CaseInsensitiveOption);
    qsizetype offset = 0;
    while (offset < bytes.size() && rows.size() < 400) {
        auto newline = bytes.indexOf('\n', offset);
        if (newline < 0) newline = bytes.size();
        auto line = bytes.mid(offset, newline - offset);
        if (line.endsWith('\r')) line.chop(1);
        offset = newline + 1;
        const auto match = head.match(QString::fromLatin1(line));
        if (!match.hasMatch()) continue;
        const auto attributes = match.captured(1);
        auto rest = line.mid(match.capturedLength());
        QByteArray name;
        if (rest.startsWith('"') && rest.endsWith('"') && rest.size() >= 2) {
            name = rest.mid(1, rest.size() - 2);
            if (name.contains('"') || name.contains('\\')) continue;
        } else if (rest.startsWith('{') && rest.endsWith('}')) {
            bool valid = false;
            const auto length = rest.mid(1, rest.size() - 2).toLongLong(&valid);
            if (!valid || length <= 0 || length > 1024 || offset + length > bytes.size()) continue;
            name = bytes.mid(offset, length);
            offset += length;
            const auto end = bytes.indexOf('\n', offset);
            offset = end < 0 ? bytes.size() : end + 1;
        } else {
            if (rest.isEmpty() || rest.contains(' ') || rest.contains('"')) continue;
            name = rest;
        }
        rows.append({attributes, name});
    }
    return rows;
}

QString failure(CURLcode code) {
    switch (code) {
    case CURLE_LOGIN_DENIED: return "The server rejected the login. Check the username, credential and enabled mail protocols.";
    case CURLE_PEER_FAILED_VERIFICATION: return "The server certificate could not be verified. Check the server name and certificate.";
    case CURLE_USE_SSL_FAILED: return "The server refused required STARTTLS. Check the provider’s port and encryption settings.";
    case CURLE_COULDNT_RESOLVE_HOST: return "The mail server name could not be resolved.";
    case CURLE_COULDNT_CONNECT: return "Could not connect to the mail server. Check the network, host and port.";
    case CURLE_OPERATION_TIMEDOUT: return "The mail server did not respond before the deadline.";
    default: return QString::fromLatin1(curl_easy_strerror(code));
    }
}
}

QMap<QString,QStringList> suggestMailboxRoles(const QStringList &storedNames) {
    static const QMap<QString,QStringList> conventional{
        {"drafts", {"drafts", "draft", "entwürfe", "brouillons", "borradores", "bozze", "concepten", "rascunhos", "черновики"}},
        {"sent", {"sent", "sent items", "sent mail", "sent messages", "gesendet", "gesendete objekte",
                  "gesendete elemente", "envoyés", "éléments envoyés", "enviados", "elementos enviados",
                  "inviata", "posta inviata", "verzonden", "verzonden items", "отправленные"}},
        {"trash", {"trash", "deleted", "deleted items", "deleted messages", "bin", "papierkorb",
                   "gelöschte elemente", "corbeille", "éléments supprimés", "papelera", "elementos eliminados",
                   "cestino", "prullenbak", "lixeira", "корзина"}},
        {"junk", {"junk", "junk e-mail", "junk email", "spam", "bulk mail", "spamverdacht", "indésirables",
                  "courrier indésirable", "correo no deseado", "posta indesiderata", "ongewenste e-mail", "спам"}},
        {"archive", {"archive", "archives", "archiv", "archivio", "archivo", "archief", "архив"}},
    };
    QMap<QString,QStringList> result;
    for (const auto &stored : storedNames) {
        // Compare the final hierarchy level, so "INBOX.Sent" and "[Gmail]/Spam" are recognized.
        const auto leaf = ImapMailbox::display(stored).section(QRegularExpression("[/.]"), -1).trimmed().toCaseFolded();
        for (auto role = conventional.cbegin(); role != conventional.cend(); ++role)
            if (role.value().contains(leaf)) result[role.key()].append(stored);
    }
    for (auto role = result.begin(); role != result.end();) {
        if (role.value().size() != 1) role = result.erase(role);
        else ++role;
    }
    return result;
}

bool validMailAddress(const QString &address) {
    static const QRegularExpression syntax(R"(^[A-Za-z0-9!#$%&'*+=?^_`{|}~.-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,63}\z)");
    return address.size() <= 254 && !address.contains("..") && syntax.match(address).hasMatch();
}

ImapFolders discoverImapFolders(MailEndpoint endpoint, const std::atomic_bool *stop, const QByteArray &ca) {
    ImapFolders result;
    Buffer response{{}, 0, 512 * 1024};
    auto request = connectOptions(endpoint, "imap,imaps", stop, ca);
    if (!request) { result.error = "Check the IMAP endpoint and credentials."; return result; }
    const auto address = server(endpoint, "imap", "imaps").toEncoded();
    auto *curl = request.get();
    curl_easy_setopt(curl, CURLOPT_URL, address.constData());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    // UTF-8 mailbox names are used only after the server confirms ENABLE UTF8=ACCEPT on this
    // connection. Otherwise the server lists modified UTF-7 names.
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "CAPABILITY");
    auto code = curl_easy_perform(curl);
    if (code != CURLE_OK) { result.error = failure(code); return result; }
    bool utf8 = false;
    const auto clearHeaders = qScopeGuard([curl] { curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, discard); });
    if (capabilities(response.bytes).utf8Accept) {
        // libcurl reports the untagged ENABLED reply only through the protocol-line callback.
        Buffer protocolLines{{}, 0, 16384};
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, collect);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &protocolLines);
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "ENABLE UTF8=ACCEPT");
        code = curl_easy_perform(curl);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, discard);
        utf8 = code == CURLE_OK && utf8Enabled(protocolLines.bytes);
    }
    response.bytes.clear();
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "LIST \"\" \"*\"");
    code = curl_easy_perform(curl);
    if (code != CURLE_OK && utf8) {
        // Some servers return UTF-8 names as literals, which this transport cannot stream.
        // A new connection without ENABLE lists the same mailboxes in modified UTF-7.
        utf8 = false;
        response.bytes.clear();
        curl_easy_setopt(curl, CURLOPT_FRESH_CONNECT, 1L);
        code = curl_easy_perform(curl);
        curl_easy_setopt(curl, CURLOPT_FRESH_CONNECT, 0L);
    }
    result.utf8 = utf8;
    if (code != CURLE_OK) { result.error = failure(code); return result; }
    for (const auto &[attributes, wire] : listRows(response.bytes)) {
        if (result.names.size() >= 200) break;
        if (attributes.contains(QStringLiteral("\\Noselect"), Qt::CaseInsensitive) ||
            attributes.contains(QStringLiteral("\\NonExistent"), Qt::CaseInsensitive)) continue;
        bool valid = false;
        const auto name = ImapMailbox::fromWire(wire, utf8, &valid);
        if (!valid || !safeMailbox(name)) {
            ++result.unsupported;
            continue;
        }
        if (!result.names.contains(name)) result.names.append(name);
        const auto flags = attributes.toLower().split(' ',Qt::SkipEmptyParts);
        for (const auto &use : {"drafts","archive","trash","sent","junk"}) {
            if (!flags.contains(QStringLiteral("\\") + QString::fromLatin1(use))) continue;
            auto &names = result.specialUse[QString::fromLatin1(use)];
            if (!names.contains(name)) names.append(name);
        }
    }
    const auto conventional = suggestMailboxRoles(result.names);
    for (auto role = conventional.cbegin(); role != conventional.cend(); ++role) {
        if (!result.specialUse.value(role.key()).isEmpty()) continue;
        result.specialUse[role.key()] = role.value();
        result.nameSuggestedRoles.append(role.key());
    }
    return result;
}

ImapBatch readImap(MailEndpoint endpoint, const QString &folder, const std::atomic_bool *stop, const QByteArray &ca, ImapCursor cursor, const QList<ImapFlagChange> &changes) {
    ImapBatch result;
    auto request = connectOptions(endpoint, "imap,imaps", stop, ca);
    if (!request || !safeMailbox(folder)) {
        result.error = "Check the IMAP endpoint, mailbox and credentials.";
        return result;
    }
    auto *c = request.get();
    const auto clearCallbacks = qScopeGuard([c] {
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, discard);
        curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, discard);
    });
    const auto base = server(endpoint, "imap", "imaps").toEncoded();
    QElapsedTimer timer;
    timer.start();
    const auto fetch = [&](const QByteArray &url, const char *command, Buffer &destination) {
        const auto remaining = 30000 - timer.elapsed();
        if (remaining <= 0 || (stop && stop->load())) {
            result.error = "IMAP receive stopped before finishing the batch.";
            return false;
        }
        curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, long(qMin(remaining, qint64(9000))));
        curl_easy_setopt(c, CURLOPT_URL, url.constData());
        curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, command);
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &destination);
        const auto code = curl_easy_perform(c);
        if (code == CURLE_OK) return true;
        result.error = failure(code);
        return false;
    };
    // ASCII folders keep the established exchange. International folders negotiate UTF-8
    // on this connection when offered, and otherwise use modified UTF-7.
    bool utf8 = false;
    if (ImapMailbox::international(folder)) {
        Buffer negotiation{{}, 0, 16384};
        if (!fetch(base, "CAPABILITY", negotiation)) return result;
        if (capabilities(negotiation.bytes).utf8Accept) {
            Buffer protocolLines{{}, 0, 16384};
            curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, collect);
            curl_easy_setopt(c, CURLOPT_HEADERDATA, &protocolLines);
            utf8 = fetch(base, "ENABLE UTF8=ACCEPT", negotiation) && utf8Enabled(protocolLines.bytes);
            curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, discard);
            result.error.clear();
        }
    }
    const auto mailboxName = ImapMailbox::toWire(folder, utf8);
    const auto path = base + '/' + mailboxName.toPercentEncoding();
    const QByteArray statusRequest = "STATUS \"" + mailboxName + "\" (UIDVALIDITY)";
    Buffer status{{}, 0, 16384};
    if (!fetch(base, statusRequest.constData(), status)) return result;
    static const QRegularExpression epoch(R"(^\* STATUS .+ \(UIDVALIDITY ([0-9]{1,10})\)\r?$)",
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);
    const auto stamp = epoch.match(QString::fromLatin1(status.bytes));
    result.validity = stamp.captured(1).toUInt();
    if (!result.validity) {
        result.error = "IMAP did not report a usable UIDVALIDITY.";
        return result;
    }
    if (cursor.validity != result.validity) cursor.lastUid = 0;
    const auto qualified = path + ";UIDVALIDITY=" + QByteArray::number(result.validity);
    // A complete UID inventory also detects removals. Only UIDs above the cursor fetch bodies.
    Buffer list{{}, 0, 1024 * 1024};
    if (!fetch(qualified, "UID SEARCH ALL", list)) return result;
    QList<quint32> ids;
    bool found = false;
    for (const auto &line : list.bytes.split('\n')) {
        const auto parts = line.simplified().split(' ');
        if (parts.value(0) != "*" || parts.value(1).toUpper() != "SEARCH") continue;
        if (found) {
            result.error = "IMAP returned conflicting mailbox inventories.";
            return result;
        }
        found = true;
        for (qsizetype i = 2; i < parts.size(); ++i) {
            bool valid = false;
            const auto uid = parts.at(i).toUInt(&valid);
            static const QRegularExpression decimal(R"(^[0-9]{1,10}\z)");
            if (!valid || !uid || !decimal.match(QString::fromLatin1(parts.at(i))).hasMatch() || result.inventory.contains(uid)) {
                result.error = "IMAP returned an invalid mailbox inventory. Existing messages were preserved.";
                return result;
            }
            result.inventory.insert(uid);
            if (uid > cursor.lastUid) ids.append(uid);
        }
    }
    if (!found) {
        result.error = "IMAP returned an unsupported UID search response.";
        return result;
    }
    result.searched = true;
    if (cursor.lastUid) {
        for (const auto &change : changes.mid(0, 20)) {
            if (!change.uid || change.uid > cursor.lastUid || !result.inventory.contains(change.uid)) continue;
            const auto command = "UID STORE " + QByteArray::number(change.uid) +
                (change.enabled ? " +FLAGS.SILENT (" : " -FLAGS.SILENT (") +
                (change.flagged ? "\\Flagged)" : "\\Seen)");
            Buffer response{{}, 0, 16384};
            if (!fetch(qualified, command.constData(), response)) return result;
            result.confirmedChanges.append(change);
        }
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    result.more = ids.size() > 20;
    static const QRegularExpression flags(R"(\bFLAGS \(([^)]{0,2048})\))", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression uidField(R"(\bUID ([0-9]{1,10})\b)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression literal(R"(\{([0-9]{1,10})\}\r?\n\z)");
    const auto flagState = [&](const QString &header, quint32 uid) {
        const auto values = flags.match(header).captured(1).toLower().split(' ', Qt::SkipEmptyParts);
        return ImapMessage{uid,values.contains(QStringLiteral("\\seen")),values.contains(QStringLiteral("\\flagged")),{}};
    };
    qsizetype budget = 2 * maxMessage;
    for (const auto uid : ids.mid(0, 20)) {
        if (!budget) { result.more = true; break; }
        const auto command = "UID FETCH " + QByteArray::number(uid) + " (UID FLAGS BODY.PEEK[])";
        Buffer message{{}, 0, qMin(maxMessage, budget) + 4096};
        if (!fetch(qualified, command.constData(), message)) break;
        bool valid = false;
        qsizetype offset = 0;
        while (offset < message.bytes.size()) {
            const auto newline = message.bytes.indexOf('\n', offset);
            if (newline < 0) break;
            const auto head = QString::fromLatin1(message.bytes.mid(offset, newline - offset + 1));
            const auto length = literal.match(head).captured(1).toLongLong();
            if (head.startsWith("* ") && uidField.match(head).captured(1).toUInt() == uid &&
                length > 0 && length <= qMin(maxMessage, budget) && length <= message.bytes.size() - newline - 1) {
                auto item = flagState(head, uid);
                item.raw = message.bytes.mid(newline + 1, length);
                budget -= length;
                result.messages.append(std::move(item));
                valid = true;
                break;
            }
            offset = newline + 1;
        }
        if (!valid) {
            result.error = "IMAP message was unavailable or exceeded the supported size. Its UID was not checkpointed.";
            break;
        }
    }
    if (result.error.isEmpty() && cursor.lastUid) {
        const auto lower = qMax(quint32(1), cursor.lastUid > 199 ? cursor.lastUid - 199 : 1);
        const auto command = "UID FETCH " + QByteArray::number(lower) + ":" + QByteArray::number(cursor.lastUid) + " (UID FLAGS)";
        Buffer response{{}, 0, 256 * 1024};
        Buffer protocolLines{{}, 0, 256 * 1024};
        curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, collect);
        curl_easy_setopt(c, CURLOPT_HEADERDATA, &protocolLines);
        if (fetch(qualified, command.constData(), response)) {
            if (response.bytes.isEmpty()) response.bytes = protocolLines.bytes;
            for (const auto &line : response.bytes.split('\n')) {
                const auto header = QString::fromLatin1(line);
                const auto uid = uidField.match(header).captured(1).toUInt();
                if (header.startsWith("* ") && uid >= lower && uid <= cursor.lastUid && flags.match(header).hasMatch())
                    result.flagUpdates.append(flagState(header, uid));
            }
        }
    }
    return result;
}

ImapEditResult modifyImapMailbox(MailEndpoint endpoint, const QString &source, const QString &destination,
                                  const std::atomic_bool *stop, const QByteArray &ca) {
    if (!safeMailbox(destination) || destination.compare("INBOX", Qt::CaseInsensitive) == 0 ||
        (!source.isEmpty() && (!safeMailbox(source) || source.compare("INBOX", Qt::CaseInsensitive) == 0 ||
                              source.compare(destination, Qt::CaseInsensitive) == 0)))
        return {ImapEditOutcome::Blocked, "Choose a valid custom mailbox name. INBOX is reserved."};
    auto request = connectOptions(endpoint, "imap,imaps", stop, ca);
    if (!request || (stop && stop->load()))
        return {ImapEditOutcome::Blocked, "Check the IMAP endpoint and credentials."};
    const auto address = server(endpoint, "imap", "imaps").toEncoded();
    auto *curl = request.get();
    curl_easy_setopt(curl, CURLOPT_URL, address.constData());
    bool utf8 = false;
    Buffer response{{}, 0, 16384};
    const auto clearCallbacks = qScopeGuard([curl] { curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, discard); });
    if (ImapMailbox::international(destination) || ImapMailbox::international(source)) {
        // Modified UTF-7 is valid on every IMAP4rev1 connection that has not enabled UTF-8.
        // Only a UTF8=ONLY server requires enabling UTF-8 on the connection that changes the folder.
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
        curl_easy_setopt(curl, CURLOPT_FRESH_CONNECT, 1L);
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "CAPABILITY");
        if (curl_easy_perform(curl) != CURLE_OK)
            return {ImapEditOutcome::Blocked, "Check the IMAP endpoint and credentials."};
        if (capabilities(response.bytes).utf8Only) {
            Buffer protocolLines{{}, 0, 16384};
            curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, collect);
            curl_easy_setopt(curl, CURLOPT_HEADERDATA, &protocolLines);
            curl_easy_setopt(curl, CURLOPT_FRESH_CONNECT, 0L);
            curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "ENABLE UTF8=ACCEPT");
            const auto enabled = curl_easy_perform(curl);
            curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, discard);
            if (enabled != CURLE_OK || !utf8Enabled(protocolLines.bytes))
                return {ImapEditOutcome::Blocked, "The server requires UTF-8 mailbox names but did not enable them."};
            utf8 = true;
        }
    }
    const auto target = '\"' + ImapMailbox::toWire(destination, utf8) + '\"';
    const auto command = source.isEmpty() ? "CREATE " + target
                                          : "RENAME \"" + ImapMailbox::toWire(source, utf8) + "\" " + target;
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, command.constData());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, discard);
    // A UTF-8 session must stay on its negotiated connection; otherwise always use a new one.
    curl_easy_setopt(curl, CURLOPT_FRESH_CONNECT, utf8 ? 0L : 1L);
    curl_easy_setopt(curl, CURLOPT_FORBID_REUSE, 1L);
    const auto code = curl_easy_perform(curl);
    if (code != CURLE_OK)
        return {ImapEditOutcome::Uncertain, "The server did not confirm the folder change. Discover the server folders before retrying. " + failure(code)};
    return {ImapEditOutcome::Accepted, "Server folder change accepted. Discover IMAP folders to update the mappings."};
}

ImapEditResult editImapMessage(MailEndpoint endpoint, const QString &source, const QString &destination,
                               quint32 validity, quint32 uid, const std::atomic_bool *stop, const QByteArray &ca) {
    const bool expunge = destination.isEmpty();
    if (!validity || !uid || !safeMailbox(source) ||
        (!expunge && (!safeMailbox(destination) || source.compare(destination, Qt::CaseInsensitive) == 0)))
        return {ImapEditOutcome::Blocked, "The IMAP mailbox or message identity is invalid."};
    auto request = connectOptions(endpoint, "imap,imaps", stop, ca);
    if (!request) return {ImapEditOutcome::Blocked, "Check the IMAP endpoint and credentials."};
    auto *c = request.get();
    const auto base = server(endpoint, "imap", "imaps").toEncoded();
    const bool international = ImapMailbox::international(source) || ImapMailbox::international(destination);
    QElapsedTimer elapsed;
    elapsed.start();
    Buffer response{{}, 0, 32768};
    // Keep the callback valid even during libcurl cleanup.
    const auto clearCallbacks = qScopeGuard([c] { curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, discard); });
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &response);
    const auto command = [&](const QByteArray &url, const QByteArray &verb, bool mutating = false) {
        const auto timeLeft = 30000 - elapsed.elapsed();
        if (timeLeft <= 0 || (stop && stop->load())) return CURLE_ABORTED_BY_CALLBACK;
        response.bytes.clear();
        curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, long(qMin(timeLeft, qint64(9000))));
        // A fresh connection prevents libcurl from replaying a write after a reused
        // connection closes before returning its result.
        curl_easy_setopt(c, CURLOPT_FRESH_CONNECT, mutating ? 1L : 0L);
        curl_easy_setopt(c, CURLOPT_FORBID_REUSE, mutating ? 1L : 0L);
        curl_easy_setopt(c, CURLOPT_URL, url.constData());
        curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, verb.constData());
        return curl_easy_perform(c);
    };

    auto code = command(base, "CAPABILITY");
    if (code != CURLE_OK) return {ImapEditOutcome::Blocked, failure(code)};
    const auto offered = capabilities(response.bytes);
    const bool supported = expunge ? offered.uidplus : offered.move;
    // A UTF8=ONLY server needs UTF-8 enabled on each connection that names an international
    // mailbox. Other servers keep modified UTF-7, which needs no negotiation.
    const bool utf8 = international && offered.utf8Only;
    const auto enable = [&](bool fresh) {
        if (!utf8) return CURLE_OK;
        Buffer protocolLines{{}, 0, 16384};
        curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, collect);
        curl_easy_setopt(c, CURLOPT_HEADERDATA, &protocolLines);
        curl_easy_setopt(c, CURLOPT_FRESH_CONNECT, fresh ? 1L : 0L);
        curl_easy_setopt(c, CURLOPT_FORBID_REUSE, 0L);
        curl_easy_setopt(c, CURLOPT_URL, base.constData());
        curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, "ENABLE UTF8=ACCEPT");
        const auto result = curl_easy_perform(c);
        curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, discard);
        return result == CURLE_OK && !utf8Enabled(protocolLines.bytes) ? CURLE_QUOTE_ERROR : result;
    };
    const auto qualified = base + '/' + ImapMailbox::toWire(source, utf8).toPercentEncoding() +
                           ";UIDVALIDITY=" + QByteArray::number(validity);
    if (supported && enable(false) != CURLE_OK)
        return {ImapEditOutcome::Blocked, "The server requires UTF-8 mailbox names but did not enable them."};
    if (!supported)
        return {ImapEditOutcome::Blocked, expunge ? "The server does not advertise UIDPLUS for targeted deletion."
                                                  : "The server does not advertise IMAP MOVE."};

    const auto identifier = QByteArray::number(uid);
    code = command(qualified, "UID SEARCH UID " + identifier);
    if (code != CURLE_OK) return {ImapEditOutcome::Blocked, "The saved mailbox identity could not be verified. Sync the folder first. " + failure(code)};
    int matches = 0;
    for (const auto &line : response.bytes.split('\n')) {
        const auto tokens = line.simplified().split(' ');
        if (tokens.value(0) != "*" || tokens.value(1).toUpper() != "SEARCH") continue;
        if (tokens.size() != 3 || tokens.at(2) != identifier) {
            matches = 0;
            break;
        }
        ++matches;
    }
    if (matches != 1 || (stop && stop->load()))
        return {ImapEditOutcome::Blocked, "The server could not confirm this message UID. Sync the folder first."};

    // Mutations use a new connection. Under UTF8=ONLY that connection is enabled first and
    // then kept for the single mutating command.
    const auto mutate = [&](const QByteArray &verb) {
        if (!utf8) return command(qualified, verb, true);
        auto result = enable(true);
        if (result != CURLE_OK) return result;
        const auto timeLeft = 30000 - elapsed.elapsed();
        if (timeLeft <= 0 || (stop && stop->load())) return CURLE_ABORTED_BY_CALLBACK;
        response.bytes.clear();
        curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, long(qMin(timeLeft, qint64(9000))));
        curl_easy_setopt(c, CURLOPT_FRESH_CONNECT, 0L);
        curl_easy_setopt(c, CURLOPT_FORBID_REUSE, 1L);
        curl_easy_setopt(c, CURLOPT_URL, qualified.constData());
        curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, verb.constData());
        return curl_easy_perform(c);
    };
    if (expunge) {
        code = mutate("UID STORE " + identifier + " +FLAGS.SILENT (\\Deleted)");
        if (code == CURLE_OK) code = mutate("UID EXPUNGE " + identifier);
    } else {
        code = mutate("UID MOVE " + identifier + " \"" + ImapMailbox::toWire(destination, utf8) + "\"");
    }
    if (code != CURLE_OK)
        return {ImapEditOutcome::Uncertain, "Server outcome is uncertain. Check the source and destination before repeating. " + failure(code)};
    return {ImapEditOutcome::Accepted, expunge ? "Server confirmed targeted deletion. Sync Trash to reconcile the local copy."
                                              : "Server confirmed the move. Sync the source and destination to reconcile local copies."};
}

QString submitSmtp(MailEndpoint endpoint, const QString &from, const QStringList &to, const QByteArray &message,
                   const std::atomic_bool *stop, const QByteArray &ca) {
    if (!validMailAddress(from) || to.isEmpty() || to.size() > 30 || message.isEmpty() || message.size() > maxMessage ||
        !std::all_of(to.cbegin(), to.cend(), validMailAddress)) return "Check the sender, recipients and message size.";
    auto request = connectOptions(endpoint, "smtp,smtps", stop, ca);
    if (!request) return "Check the SMTP endpoint and credentials.";
    const auto url = server(endpoint, "smtp", "smtps").toEncoded();
    const auto sender = '<' + from.toLatin1() + '>';
    curl_slist *addresses = nullptr;
    for (const auto &address : to) {
        const auto envelope = '<' + address.toLatin1() + '>';
        auto *next = curl_slist_append(addresses, envelope.constData());
        if (!next) {
            curl_slist_free_all(addresses);
            return "Could not stage the recipient list.";
        }
        addresses = next;
    }
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> recipients(addresses, curl_slist_free_all);
    Buffer payload{message};
    auto *c = request.get();
    curl_easy_setopt(c, CURLOPT_URL, url.constData());
    curl_easy_setopt(c, CURLOPT_MAIL_FROM, sender.constData());
    curl_easy_setopt(c, CURLOPT_MAIL_RCPT, recipients.get());
    curl_easy_setopt(c, CURLOPT_UPLOAD, 1L);
    curl_easy_setopt(c, CURLOPT_READFUNCTION, upload);
    curl_easy_setopt(c, CURLOPT_READDATA, &payload);
    curl_easy_setopt(c, CURLOPT_INFILESIZE_LARGE, curl_off_t(message.size()));
    const auto code = curl_easy_perform(c);
    return code == CURLE_OK ? QString{} : failure(code);
}

bool validImapMailbox(const QString &folder) { return safeMailbox(folder); }

namespace {
QString imapQuote(const QByteArray &value) {
    QByteArray quoted = "\"";
    for (const char ch : value) {
        if (ch == '\\' || ch == '"') quoted += '\\';
        quoted += ch;
    }
    quoted += '"';
    return QString::fromLatin1(quoted);
}

bool imapLine(QSslSocket &socket, QByteArray &line, int timeoutMs, const std::atomic_bool *stop) {
    line.clear();
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (stop && stop->load()) return false;
        if (socket.canReadLine() || socket.waitForReadyRead(qMin(400, timeoutMs - int(timer.elapsed())))) {
            if (!socket.canReadLine()) continue;
            line = socket.readLine(8192);
            return !line.isEmpty();
        }
        if (socket.state() != QAbstractSocket::ConnectedState) return false;
    }
    return false;
}

bool imapCommand(QSslSocket &socket, const QByteArray &tag, const QByteArray &command, QByteArray &untagged,
                 int timeoutMs, const std::atomic_bool *stop, QString &error) {
    if (socket.write(tag + ' ' + command + "\r\n") < 0 || !socket.waitForBytesWritten(timeoutMs)) {
        error = "IMAP command could not be sent.";
        return false;
    }
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        QByteArray line;
        if (!imapLine(socket, line, qMax(200, timeoutMs - int(timer.elapsed())), stop)) {
            error = stop && stop->load() ? "IMAP watch stopped." : "IMAP watch timed out.";
            return false;
        }
        untagged += line;
        if (line.startsWith(tag + ' ')) {
            if (line.mid(tag.size() + 1).startsWith("OK")) return true;
            error = "IMAP server declined the watch request.";
            return false;
        }
    }
    error = "IMAP watch timed out.";
    return false;
}
}

ImapIdleResult waitImapIdle(MailEndpoint endpoint, const QString &folder, int timeoutMs,
                            const std::atomic_bool *stop, const QByteArray &ca) {
    ImapIdleResult result;
    if (!safeMailbox(folder) || endpoint.host.isEmpty() || endpoint.port < 1 || endpoint.login.isEmpty() ||
        endpoint.secret.isEmpty() || endpoint.oauthBearer) {
        result.error = "IMAP watch needs a password account and a mapped folder.";
        endpoint.secret.fill('\0');
        return result;
    }
    QSslSocket socket;
    socket.setPeerVerifyMode(QSslSocket::VerifyPeer);
    socket.setPeerVerifyName(endpoint.host);
    if (!ca.isEmpty()) {
        auto configuration = socket.sslConfiguration();
        configuration.setCaCertificates(QSslCertificate::fromData(ca));
        socket.setSslConfiguration(configuration);
    }
    const int limit = qBound(3000, timeoutMs, 28000);
    if (endpoint.startTls) {
        socket.connectToHost(endpoint.host, quint16(endpoint.port));
        if (!socket.waitForConnected(4000)) {
            result.error = "IMAP watch could not connect.";
            endpoint.secret.fill('\0');
            return result;
        }
    } else {
        socket.connectToHostEncrypted(endpoint.host, quint16(endpoint.port));
        if (!socket.waitForEncrypted(6000)) {
            result.error = "IMAP watch rejected the server certificate or could not start TLS.";
            endpoint.secret.fill('\0');
            return result;
        }
    }
    QByteArray greeting;
    QString error;
    if (!imapLine(socket, greeting, 4000, stop) || !greeting.startsWith("* OK")) {
        result.error = "IMAP watch did not receive a greeting.";
        endpoint.secret.fill('\0');
        return result;
    }
    QByteArray capabilities;
    if (!imapCommand(socket, "A1", "CAPABILITY", capabilities, 4000, stop, error)) {
        result.error = error;
        endpoint.secret.fill('\0');
        return result;
    }
    if (endpoint.startTls) {
        if (!capabilities.toUpper().contains("STARTTLS")) {
            result.error = "IMAP watch requires STARTTLS.";
            endpoint.secret.fill('\0');
            return result;
        }
        QByteArray ignored;
        if (!imapCommand(socket, "A2", "STARTTLS", ignored, 4000, stop, error)) {
            result.error = error;
            endpoint.secret.fill('\0');
            return result;
        }
        socket.startClientEncryption();
        if (!socket.waitForEncrypted(6000)) {
            result.error = "IMAP watch rejected the server certificate.";
            endpoint.secret.fill('\0');
            return result;
        }
        capabilities.clear();
        if (!imapCommand(socket, "A3", "CAPABILITY", capabilities, 4000, stop, error)) {
            result.error = error;
            endpoint.secret.fill('\0');
            return result;
        }
    }
    QByteArray loginReply;
    const QByteArray login = "LOGIN " + imapQuote(endpoint.login).toLatin1() + ' ' + imapQuote(endpoint.secret).toLatin1();
    endpoint.secret.fill('\0');
    if (!imapCommand(socket, "A4", login, loginReply, 5000, stop, error)) {
        result.error = "IMAP watch could not sign in.";
        return result;
    }
    QByteArray selected;
    if (!imapCommand(socket, "A5", "SELECT " + imapQuote(folder.toLatin1()).toLatin1(), selected, 5000, stop, error)) {
        result.error = error;
        return result;
    }
    if (!capabilities.toUpper().contains("IDLE")) {
        result.supported = false;
        result.error = "This server does not offer IMAP IDLE. Testament will check the folder on a timer.";
        QByteArray ignored;
        imapCommand(socket, "A6", "LOGOUT", ignored, 2000, stop, error);
        return result;
    }
    result.supported = true;
    if (socket.write("A7 IDLE\r\n") < 0 || !socket.waitForBytesWritten(2000)) {
        result.error = "IMAP IDLE could not start.";
        return result;
    }
    QByteArray line;
    if (!imapLine(socket, line, 4000, stop) || !line.startsWith('+')) {
        result.error = "IMAP IDLE was not accepted.";
        return result;
    }
    QElapsedTimer idle;
    idle.start();
    while (idle.elapsed() < limit) {
        if (stop && stop->load()) break;
        if (!socket.waitForReadyRead(400)) continue;
        while (socket.canReadLine()) {
            const auto notice = socket.readLine(8192).toUpper();
            if (notice.contains(" EXISTS") || notice.contains(" RECENT") || notice.contains(" EXPUNGE") ||
                notice.contains(" FETCH"))
                result.changed = true;
        }
        if (result.changed) break;
    }
    socket.write("DONE\r\n");
    socket.waitForBytesWritten(1000);
    QByteArray ignored;
    imapCommand(socket, "A8", "LOGOUT", ignored, 1500, stop, error);
    return result;
}
