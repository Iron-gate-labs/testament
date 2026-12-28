#include "pinnedhttps.h"
#include <QHostInfo>
#include <QStringList>
#include <curl/curl.h>
#include <arpa/inet.h>
#include <algorithm>
#include <memory>
#include <netinet/in.h>
#include <sys/socket.h>

namespace {
struct Transfer {
    QByteArray body;
    qint64 limit = 0;
    bool overflow = false;
    const std::atomic_bool *stop = nullptr;
    QList<QHostAddress> allowed;
    bool unexpectedDestination = false;
};

size_t receive(char *data, size_t size, size_t count, void *opaque) {
    auto &t = *static_cast<Transfer *>(opaque);
    const auto bytes = qint64(size * count);
    if (bytes > t.limit - t.body.size()) { t.overflow = true; return 0; }
    t.body.append(data, bytes);
    return size_t(bytes);
}

int progress(void *opaque, curl_off_t total, curl_off_t, curl_off_t, curl_off_t) {
    auto &t = *static_cast<Transfer *>(opaque);
    if (total > t.limit) { t.overflow = true; return 1; }
    return t.stop && t.stop->load() ? 1 : 0;
}

QHostAddress fromSockaddr(const sockaddr *address) {
    QHostAddress result;
    if (address) result.setAddress(address);
    return result;
}

bool sameAddress(const QHostAddress &a, const QHostAddress &b) {
    bool mappedA = false, mappedB = false;
    const auto v4a = a.toIPv4Address(&mappedA), v4b = b.toIPv4Address(&mappedB);
    if (mappedA && mappedB) return v4a == v4b;
    return a.isEqual(b, QHostAddress::TolerantConversion);
}

curl_socket_t openSocket(void *opaque, curlsocktype purpose, curl_sockaddr *address) {
    auto &t = *static_cast<Transfer *>(opaque);
    const auto destination = fromSockaddr(&address->addr);
    const bool permitted = purpose == CURLSOCKTYPE_IPCXN && std::any_of(t.allowed.cbegin(), t.allowed.cend(),
        [&](const QHostAddress &allowed) { return sameAddress(allowed, destination); });
    if (!permitted) {
        t.unexpectedDestination = true;
        return CURL_SOCKET_BAD;
    }
    return socket(address->family, address->socktype, address->protocol);
}
}

PinnedResult pinnedHttpsGet(const PinnedFetch &fetch, const std::atomic_bool *stop,
                            const std::function<bool(const QHostAddress &)> &privateAddress,
                            const PinnedResolver &resolver) {
    PinnedResult result;
    const auto &url = fetch.url;
    if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty() ||
        fetch.limit <= 0) {
        result.error = "The file link is not a valid HTTPS address.";
        result.refused = true;
        return result;
    }
    const int port = url.port(443);
    QHostAddress literal;
    QList<QHostAddress> addresses;
    if (literal.setAddress(url.host())) addresses = {literal};
    else if (resolver) addresses = resolver(url.host());
    else {
        const auto info = QHostInfo::fromName(url.host());
        if (info.error() == QHostInfo::NoError) addresses = info.addresses();
    }
    if (addresses.isEmpty()) {
        result.error = "The file host could not be resolved. Nothing was downloaded.";
        result.refused = true;
        return result;
    }
    for (const auto &address : addresses) {
        if (address.protocol() != QAbstractSocket::IPv4Protocol && address.protocol() != QAbstractSocket::IPv6Protocol) {
            result.error = "The file host returned an unsupported address. Nothing was downloaded.";
            result.refused = true;
            return result;
        }
        if (!fetch.allowPrivate && privateAddress(address)) {
            result.error = "The file host resolves to a private or local network address. Nothing was downloaded.";
            result.refused = true;
            return result;
        }
    }
    result.pinned = addresses;
    if (stop && stop->load()) { result.error = "Download stopped."; return result; }

    static const auto initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(initialized == CURLE_OK ? curl_easy_init() : nullptr,
                                                             curl_easy_cleanup);
    if (!handle) { result.error = "The secure download could not start."; return result; }
    auto *c = handle.get();
    QStringList pinnedText;
    for (const auto &address : addresses)
        pinnedText.append(address.protocol() == QAbstractSocket::IPv6Protocol ? '[' + address.toString() + ']'
                                                                               : address.toString());
    const auto host = QUrl::toAce(url.host());
    const QByteArray entry = host + ':' + QByteArray::number(port) + ':' + pinnedText.join(',').toLatin1();
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> resolve(curl_slist_append(nullptr, entry.constData()),
                                                                       curl_slist_free_all);
    Transfer transfer;
    transfer.limit = fetch.limit;
    transfer.stop = stop;
    transfer.allowed = addresses;
    const auto encoded = url.toEncoded(QUrl::RemoveFragment);
    curl_blob ca{const_cast<char *>(fetch.caCertificatesPem.constData()), size_t(fetch.caCertificatesPem.size()),
                 CURL_BLOB_COPY};
    if (curl_easy_setopt(c, CURLOPT_URL, encoded.constData()) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https") != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https") != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_PROXY, "") != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_NOPROXY, "*") != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_RESOLVE, resolve.get()) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_SSLVERSION, long(CURL_SSLVERSION_TLSv1_2)) != CURLE_OK ||
        (!fetch.caCertificatesPem.isEmpty() && curl_easy_setopt(c, CURLOPT_CAINFO_BLOB, &ca) != CURLE_OK) ||
        curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, nullptr) != CURLE_OK ||
        curl_easy_setopt(c, CURLOPT_MAXFILESIZE_LARGE, curl_off_t(fetch.limit)) != CURLE_OK) {
        result.error = "The secure download could not be configured.";
        return result;
    }
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, nullptr);
    curl_easy_setopt(c, CURLOPT_COOKIEFILE, nullptr);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 15000L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, long(fetch.timeoutMs));
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &transfer);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &transfer);
    curl_easy_setopt(c, CURLOPT_OPENSOCKETFUNCTION, openSocket);
    curl_easy_setopt(c, CURLOPT_OPENSOCKETDATA, &transfer);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "Testament");
    const auto code = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    result.status = int(status);
    if (transfer.unexpectedDestination) {
        result.error = "The connection tried an address that was not checked. Nothing was kept.";
        transfer.body.fill('\0');
        return result;
    }
    if (transfer.overflow || code == CURLE_FILESIZE_EXCEEDED) {
        result.error = "The file exceeded its size limit and was discarded.";
        transfer.body.fill('\0');
        return result;
    }
    if (code != CURLE_OK) {
        result.error = stop && stop->load() ? QString("Download stopped.")
                                            : QString("The file could not be downloaded securely. ") + curl_easy_strerror(code);
        transfer.body.fill('\0');
        return result;
    }
    result.body = std::move(transfer.body);
    return result;
}
