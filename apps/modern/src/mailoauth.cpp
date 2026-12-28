#include "mailoauth.h"
#include <QJsonDocument>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QJsonObject>
#include <curl/curl.h>
#include <algorithm>
#include <memory>

namespace {
bool tokenBytes(const QByteArray &value) {
    return !value.isEmpty() && value.size() <= 8192 &&
        std::all_of(value.cbegin(), value.cend(), [](unsigned char c) { return c >= 33 && c <= 126; });
}

size_t append(char *data, size_t size, size_t count, void *context) {
    auto &out = *static_cast<QByteArray *>(context);
    if (size && count > size_t(65536 - out.size()) / size) return 0;
    out.append(data, qsizetype(size * count));
    return size * count;
}

int progress(void *context, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<const std::atomic_bool *>(context)->load();
}
}

MailOAuthProvider mailOAuthProvider(const QString &host, const QString &protocol) {
    const auto name = host.toLower();
    if ((protocol == "imap" && name == "imap.gmail.com") || (protocol == "smtp" && name == "smtp.gmail.com"))
        return {"Google",QUrl("https://oauth2.googleapis.com/token"),
                QUrl("https://accounts.google.com/o/oauth2/v2/auth"),"https://mail.google.com/"};
    if ((protocol == "imap" && name == "outlook.office365.com") ||
        (protocol == "smtp" && (name == "smtp-mail.outlook.com" || name == "smtp.office365.com")))
        return {"Microsoft",QUrl("https://login.microsoftonline.com/common/oauth2/v2.0/token"),
                QUrl("https://login.microsoftonline.com/common/oauth2/v2.0/authorize"),
                "offline_access https://outlook.office.com/IMAP.AccessAsUser.All https://outlook.office.com/SMTP.Send"};
    return {};
}

static MailOAuthTokens exchangeToken(const QUrl &url, QByteArray form, const std::atomic_bool *cancel,
                                    const QByteArray &fixtureCa) {
    if (url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment()) {
        form.fill('\0');
        return {{}, {}, "The OAuth token endpoint must use verified HTTPS."};
    }
    static const auto initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> request(
        initialized == CURLE_OK ? curl_easy_init() : nullptr, curl_easy_cleanup);
    if (!request) return {{}, {}, "Could not initialize the OAuth request."};
    const auto address = url.toEncoded();
    QByteArray reply;
    auto *curl = request.get();
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_SSLVERSION, long(CURL_SSLVERSION_TLSv1_2));
    if (!fixtureCa.isEmpty()) curl_easy_setopt(curl, CURLOPT_CAINFO, fixtureCa.constData());
    curl_easy_setopt(curl, CURLOPT_PROXY, "");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 4000L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 12000L);
    if (cancel) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, const_cast<std::atomic_bool *>(cancel));
    }
    curl_easy_setopt(curl, CURLOPT_URL, address.constData());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, form.constData());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, curl_off_t(form.size()));
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, append);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &reply);
    const auto code = curl_easy_perform(curl);
    form.fill('\0');
    if (code != CURLE_OK) return {{}, {}, "The OAuth HTTPS request failed certificate, network or size checks."};
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    if (status != 200) return {{}, {}, QString("The OAuth provider rejected the exchange (HTTP %1).").arg(status)};
    const auto document = QJsonDocument::fromJson(reply).object();
    reply.fill('\0');
    const auto access = document.value("access_token").toString().toUtf8();
    const auto rotated = document.value("refresh_token").toString().toUtf8();
    if (document.value("token_type").toString().compare("Bearer", Qt::CaseInsensitive) != 0 ||
        !tokenBytes(access) || (!rotated.isEmpty() && !tokenBytes(rotated)))
        return {{}, {}, "The OAuth provider did not return a usable bearer token."};
    return {access, rotated, {}};
}

namespace {
QByteArray encode(const QByteArray &value) {
    return QUrl::toPercentEncoding(QString::fromLatin1(value));
}

QByteArray entropy() {
    QByteArray bytes(32, '\0');
    for (auto &byte : bytes) byte = char(QRandomGenerator::system()->generate() & 0xff);
    return bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}
}

MailOAuthTokens exchangeMailRefreshToken(const QUrl &url, QByteArray client, QByteArray secret, QByteArray refresh,
                                        const std::atomic_bool *cancel, const QByteArray &fixtureCa) {
    if (!tokenBytes(client) || !tokenBytes(refresh) || (!secret.isEmpty() && !tokenBytes(secret)))
        return {{}, {}, "Check the OAuth client ID and refresh credential."};
    auto form = "grant_type=refresh_token&client_id=" + encode(client) + "&refresh_token=" + encode(refresh);
    if (!secret.isEmpty()) form += "&client_secret=" + encode(secret);
    refresh.fill('\0');
    secret.fill('\0');
    return exchangeToken(url, std::move(form), cancel, fixtureCa);
}

MailOAuthConsent prepareMailConsent(const MailOAuthProvider &provider, const QString &client,
                                    quint16 port, const QString &login) {
    static const QRegularExpression clientId(R"(^[A-Za-z0-9._:-]{1,253}\z)");
    if (!port || provider.authorizationEndpoint.scheme() != "https" || provider.scope.isEmpty() ||
        !clientId.match(client).hasMatch()) return {};
    MailOAuthConsent consent;
    consent.redirect = QUrl(QString("http://127.0.0.1:%1/oauth/callback").arg(port));
    consent.authorization = provider.authorizationEndpoint;
    consent.state = entropy();
    consent.verifier = entropy();
    const auto challenge = QCryptographicHash::hash(consent.verifier, QCryptographicHash::Sha256)
                               .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    QUrlQuery query;
    query.addQueryItem("client_id", client);
    query.addQueryItem("response_type", "code");
    query.addQueryItem("redirect_uri", consent.redirect.toString());
    query.addQueryItem("scope", QString::fromLatin1(QUrl::toPercentEncoding(provider.scope)));
    query.addQueryItem("state", QString::fromLatin1(consent.state));
    query.addQueryItem("code_challenge", QString::fromLatin1(challenge));
    query.addQueryItem("code_challenge_method", "S256");
    query.addQueryItem("prompt", "consent");
    if (!login.isEmpty()) query.addQueryItem("login_hint", QString::fromLatin1(QUrl::toPercentEncoding(login)));
    if (provider.name == "Google") query.addQueryItem("access_type", "offline");
    consent.authorization.setQuery(query);
    return consent;
}

QByteArray mailConsentCode(const MailOAuthConsent &consent, const QByteArray &requestTarget) {
    if (consent.state.isEmpty() || !requestTarget.startsWith("/oauth/callback?") || requestTarget.size() > 8192)
        return {};
    const auto target = QUrl::fromEncoded(requestTarget, QUrl::StrictMode);
    if (!target.isValid() || !target.isRelative() || target.hasFragment()) return {};
    const QUrlQuery query(target);
    const auto states = query.allQueryItemValues("state", QUrl::FullyDecoded);
    const auto codes = query.allQueryItemValues("code", QUrl::FullyDecoded);
    if (states.size() != 1 || states.first().toUtf8() != consent.state || codes.size() != 1 || query.hasQueryItem("error"))
        return {};
    const auto code = codes.first().toUtf8();
    return tokenBytes(code) ? code : QByteArray{};
}

MailOAuthTokens exchangeMailAuthorizationCode(const QUrl &url, QByteArray client, QByteArray secret,
                                              QByteArray code, const MailOAuthConsent &consent,
                                              const std::atomic_bool *cancel, const QByteArray &fixtureCa) {
    if (!tokenBytes(client) || !tokenBytes(code) || consent.verifier.size() != 43 ||
        (!secret.isEmpty() && !tokenBytes(secret)) || consent.redirect.host() != "127.0.0.1" ||
        consent.redirect.scheme() != "http" || consent.redirect.path() != "/oauth/callback")
        return {{}, {}, "The OAuth authorization code or callback is invalid."};
    auto form = "grant_type=authorization_code&client_id=" + encode(client) + "&code=" + encode(code) +
        "&redirect_uri=" + encode(consent.redirect.toEncoded()) + "&code_verifier=" + encode(consent.verifier);
    if (!secret.isEmpty()) form += "&client_secret=" + encode(secret);
    code.fill('\0');
    secret.fill('\0');
    return exchangeToken(url, std::move(form), cancel, fixtureCa);
}
