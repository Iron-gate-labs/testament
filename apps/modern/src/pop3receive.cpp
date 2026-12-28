#include "pop3receive.h"
#include "ircclient.h"

#include <QElapsedTimer>
#include <QRegularExpression>
#include <QUrl>
#include <curl/curl.h>
#include <algorithm>
#include <memory>

namespace {
constexpr qsizetype maxMailBytes = 16 * 1024 * 1024;
constexpr qsizetype maxBatchBytes = 32 * 1024 * 1024;
constexpr int maxMessages = 20;

struct Buffer {
    QByteArray payload;
    qsizetype limit;
};

size_t append(char *data, size_t size, size_t count, void *context) {
    auto &output = *static_cast<Buffer *>(context);
    const auto available = size_t(output.limit - output.payload.size());
    if (size && count > available / size) return 0;
    output.payload.append(data, qsizetype(size * count));
    return size * count;
}

int progress(void *context, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<const std::atomic_bool *>(context)->load();
}

bool clean(const QByteArray &value) {
    return !value.isEmpty() && value.size() <= 512
        && std::none_of(value.cbegin(), value.cend(), [](unsigned char c) { return c < 32 || c == 127; });
}
}

Pop3Result receivePop3(Pop3Mailbox mailbox, const QByteArray &caFile, const std::atomic_bool *cancelled) {
    Pop3Result result;
    if (!networkHostValid(mailbox.host) || mailbox.port < 1 || mailbox.port > 65535 ||
        !clean(mailbox.user) || !clean(mailbox.password)) {
        result.error = "Enter a valid server, port and session credentials.";
        return result;
    }
    static const CURLcode initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> request(
        initialized == CURLE_OK ? curl_easy_init() : nullptr, curl_easy_cleanup);
    if (!request) {
        result.error = "Could not initialize POP3.";
        return result;
    }
    auto *curl = request.get();
    if (curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "pop3,pop3s") != CURLE_OK ||
        curl_easy_setopt(curl, CURLOPT_USE_SSL, long(CURLUSESSL_ALL)) != CURLE_OK ||
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L) != CURLE_OK ||
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L) != CURLE_OK ||
        curl_easy_setopt(curl, CURLOPT_SSLVERSION, long(CURL_SSLVERSION_TLSv1_2)) != CURLE_OK ||
        curl_easy_setopt(curl, CURLOPT_USERNAME, mailbox.user.constData()) != CURLE_OK ||
        curl_easy_setopt(curl, CURLOPT_PASSWORD, mailbox.password.constData()) != CURLE_OK ||
        (!caFile.isEmpty() && curl_easy_setopt(curl, CURLOPT_CAINFO, caFile.constData()) != CURLE_OK)) {
        result.error = "Could not configure verified POP3 authentication.";
        return result;
    }
    mailbox.password.fill('\0');
    curl_easy_setopt(curl, CURLOPT_PROXY, "");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 4000L);
    if (cancelled) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, const_cast<std::atomic_bool *>(cancelled));
    }
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, append);

    QUrl url;
    url.setScheme(mailbox.startTls ? "pop3" : "pop3s");
    url.setHost(mailbox.host);
    url.setPort(mailbox.port);
    QElapsedTimer elapsed;
    elapsed.start();
    const auto fetch = [&](Buffer &buffer) {
        const auto left = 25000 - elapsed.elapsed();
        if (left <= 0 || (cancelled && cancelled->load())) {
            result.error = "POP3 receive stopped before completing the batch.";
            return false;
        }
        curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, long(qMin(left, qint64(8000))));
        const auto address = url.toEncoded();
        curl_easy_setopt(curl, CURLOPT_URL, address.constData());
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buffer);
        const auto code = curl_easy_perform(curl);
        if (code == CURLE_OK) return true;
        result.error = QString("POP3 failed: %1").arg(curl_easy_strerror(code));
        return false;
    };
    Buffer listing{{}, 512 * 1024};
    if (!fetch(listing)) return result;
    QList<QPair<int, qsizetype>> entries;
    const QRegularExpression syntax(R"(^(\d{1,9})\s+(\d{1,12})$)");
    for (const auto &entry : listing.payload.split('\n')) {
        const auto value = syntax.match(QString::fromLatin1(entry.trimmed()));
        if (value.hasMatch()) entries.append({value.captured(1).toInt(), value.captured(2).toLongLong()});
    }
    if (!listing.payload.trimmed().isEmpty() && entries.isEmpty()) {
        result.error = "Unexpected POP3 mailbox listing.";
        return result;
    }
    std::sort(entries.begin(), entries.end(), [](const auto &left, const auto &right) { return left.first > right.first; });
    qsizetype remaining = maxBatchBytes;
    int attempted = 0;
    for (const auto &[id, bytes] : entries) {
        if (attempted++ >= maxMessages || remaining == 0) break;
        if (id <= 0 || bytes <= 0 || bytes > qMin(maxMailBytes, remaining)) {
            ++result.oversized;
            continue;
        }
        url.setPath('/' + QString::number(id));
        Buffer message{{}, qMin(maxMailBytes, remaining)};
        if (!fetch(message)) break;
        remaining -= message.payload.size();
        result.messages.prepend(std::move(message.payload));
    }
    return result;
}
