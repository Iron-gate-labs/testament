#pragma once
#include <QByteArray>
#include <QString>
#include <QUrl>
#include <atomic>

struct MailOAuthProvider {
    QString name;
    QUrl tokenEndpoint, authorizationEndpoint;
    QString scope;
};

struct MailOAuthTokens {
    QByteArray access, rotatedRefresh;
    QString error;
};

MailOAuthProvider mailOAuthProvider(const QString &host, const QString &protocol);
MailOAuthTokens exchangeMailRefreshToken(const QUrl &url, QByteArray client, QByteArray secret, QByteArray refresh,
                                        const std::atomic_bool *cancel = nullptr, const QByteArray &fixtureCa = {});

struct MailOAuthConsent {
    QUrl authorization, redirect;
    QByteArray state, verifier;
};

MailOAuthConsent prepareMailConsent(const MailOAuthProvider &provider, const QString &client,
                                    quint16 port, const QString &login);
QByteArray mailConsentCode(const MailOAuthConsent &consent, const QByteArray &requestTarget);
MailOAuthTokens exchangeMailAuthorizationCode(const QUrl &url, QByteArray client, QByteArray secret,
                                              QByteArray code, const MailOAuthConsent &consent,
                                              const std::atomic_bool *cancel = nullptr,
                                              const QByteArray &fixtureCa = {});
