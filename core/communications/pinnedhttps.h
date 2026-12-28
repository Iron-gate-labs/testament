#pragma once
#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QString>
#include <QUrl>
#include <atomic>
#include <functional>

// One HTTPS GET whose connection is pinned to addresses that were resolved and checked once.
//
// The host name is resolved a single time. Every address must pass the private-network policy
// (unless the caller permits private destinations). libcurl is then given exactly those
// addresses (CURLOPT_RESOLVE), and the socket callback refuses any other destination, so a DNS
// answer that changes between the check and the connection (rebinding) cannot reach a new
// address. TLS still verifies the certificate against the original host name and sends it as
// SNI. Redirects are not followed, proxies are disabled and the body is bounded.
struct PinnedFetch {
    QUrl url;
    bool allowPrivate = false;
    qint64 limit = 0;
    QByteArray caCertificatesPem;   // Trust store to use; empty uses the system store.
    int timeoutMs = 120000;
};

struct PinnedResult {
    int status = 0;
    QByteArray body;
    QString error;                   // Set when nothing usable was received.
    QList<QHostAddress> pinned;      // Addresses the connection was allowed to use.
    bool refused = false;            // Refused before any connection by the address policy.
};

using PinnedResolver = std::function<QList<QHostAddress>(const QString &host)>;

PinnedResult pinnedHttpsGet(const PinnedFetch &fetch, const std::atomic_bool *stop,
                            const std::function<bool(const QHostAddress &)> &privateAddress,
                            const PinnedResolver &resolver = {});
