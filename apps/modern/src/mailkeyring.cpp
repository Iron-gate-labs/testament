#ifdef TESTAMENT_SECRET_SERVICE
#include <libsecret/secret.h>
#endif

#include "mailkeyring.h"

#ifdef TESTAMENT_SECRET_SERVICE
#include <QFutureWatcher>
#include <QProgressDialog>
#include <QTimer>
#include <QtConcurrentRun>
#include <memory>

namespace {
const SecretSchema schema = {
    "org.irongatelabs.Testament.Mail", SECRET_SCHEMA_NONE,
    {{"endpoint", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING}}
};

template<typename Action>
QByteArray runKeyring(QWidget *parent, Action action) {
    auto cancel = std::shared_ptr<GCancellable>(g_cancellable_new(), [](GCancellable *value) { g_object_unref(value); });
    QProgressDialog dialog(QObject::tr("Waiting for the desktop keyring…"), QObject::tr("Cancel"), 0, 0, parent);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.setMinimumDuration(0);
    QFutureWatcher<QByteArray> watcher;
    QObject::connect(&watcher, &QFutureWatcher<QByteArray>::finished, &dialog, &QDialog::accept);
    QObject::connect(&dialog, &QProgressDialog::canceled, &dialog, [cancel] { g_cancellable_cancel(cancel.get()); });
    QTimer::singleShot(12000, &dialog, [&dialog, cancel] {
        g_cancellable_cancel(cancel.get());
        dialog.reject();
    });
    watcher.setFuture(QtConcurrent::run([cancel, action = std::move(action)]() mutable {
        return action(cancel.get());
    }));
    if (watcher.isFinished()) return watcher.result();
    dialog.exec();
    if (watcher.isFinished() && !g_cancellable_is_cancelled(cancel.get())) return watcher.result();
    g_cancellable_cancel(cancel.get());
    return {};
}
}
#endif

bool mailKeyringAvailable() {
#ifdef TESTAMENT_SECRET_SERVICE
    return !qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS");
#else
    return false;
#endif
}

QByteArray readMailPassword(QWidget *parent, const QByteArray &identity) {
#ifdef TESTAMENT_SECRET_SERVICE
    if (!mailKeyringAvailable()) return {};
    return runKeyring(parent, [identity](GCancellable *cancel) -> QByteArray {
        auto *password = secret_password_lookup_sync(&schema, cancel, nullptr, "endpoint", identity.constData(), nullptr);
        if (!password) return {};
        QByteArray result(password);
        secret_password_free(password);
        return result;
    });
#else
    Q_UNUSED(parent);
    Q_UNUSED(identity);
    return {};
#endif
}

bool saveMailPassword(QWidget *parent, const QByteArray &identity, const QByteArray &password) {
#ifdef TESTAMENT_SECRET_SERVICE
    if (!mailKeyringAvailable()) return false;
    return !runKeyring(parent, [identity, secret = QByteArray(password.constData(), password.size())](GCancellable *cancel) mutable {
        const auto stored = secret_password_store_sync(&schema, nullptr, "Testament mail password",
            secret.constData(), cancel, nullptr, "endpoint", identity.constData(), nullptr);
        secret.fill('\0');
        return stored ? QByteArray("stored") : QByteArray{};
    }).isEmpty();
#else
    Q_UNUSED(parent);
    Q_UNUSED(identity);
    Q_UNUSED(password);
    return false;
#endif
}
