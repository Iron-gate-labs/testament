#pragma once

#include <QList>
#include <QString>
#include <QXmppDiscoveryIq.h>
#include <QXmppDiscoveryManager.h>
#include <QXmppError.h>
#include <QXmppGlobal.h>
#include <QXmppTask.h>
#include <variant>

// Normalize QXmpp 1.10 discovery tasks and the QXmpp 1.17 future API.
// Debian 13 ships QXmpp 1.10.3. Current Arch/CachyOS builds use 1.17.

struct TestamentDiscoItem {
    QString jid;
    QString node;
};

inline QList<TestamentDiscoItem> testamentDiscoItemsFromResult(const auto &result) {
    QList<TestamentDiscoItem> items;
#if QXMPP_VERSION >= QT_VERSION_CHECK(1, 17, 0)
    if (const auto *list = std::get_if<QList<QXmppDiscoItem>>(&result)) {
        for (const auto &item : *list)
            items.append({item.jid(), item.node()});
    }
#else
    if (const auto *list = std::get_if<QList<QXmppDiscoveryIq::Item>>(&result)) {
        for (const auto &item : *list)
            items.append({item.jid(), item.node()});
    }
#endif
    return items;
}

inline bool testamentDiscoIsConference(const auto &result) {
#if QXMPP_VERSION >= QT_VERSION_CHECK(1, 17, 0)
    if (const auto *details = std::get_if<QXmppDiscoInfo>(&result)) {
        for (const auto &identity : details->identities())
            if (identity.category() == QLatin1String("conference")) return true;
    }
#else
    if (const auto *details = std::get_if<QXmppDiscoveryIq>(&result)) {
        for (const auto &identity : details->identities())
            if (identity.category() == QLatin1String("conference")) return true;
    }
#endif
    return false;
}

template<typename Context, typename Callback>
void testamentRequestDiscoItems(QXmppDiscoveryManager *discovery, Context *context,
                                const QString &jid, Callback callback) {
#if QXMPP_VERSION >= QT_VERSION_CHECK(1, 17, 0)
    discovery->items(jid).then(context, [callback](auto result) {
        callback(testamentDiscoItemsFromResult(result));
    });
#else
    discovery->requestDiscoItems(jid).then(context, [callback](auto result) {
        callback(testamentDiscoItemsFromResult(result));
    });
#endif
}

template<typename Context, typename Callback>
void testamentRequestDiscoInfo(QXmppDiscoveryManager *discovery, Context *context,
                               const QString &jid, Callback callback) {
#if QXMPP_VERSION >= QT_VERSION_CHECK(1, 17, 0)
    discovery->info(jid).then(context, [callback](auto result) {
        callback(result);
    });
#else
    discovery->requestDiscoInfo(jid).then(context, [callback](auto result) {
        callback(result);
    });
#endif
}
