#include "runtimepaths.h"
#include "reviewedcollections.h"
#include "scriptureengine.h"
#include "nativecatalogue.h"
#include "scriptureinstall.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QInputDialog>
#include <QLineEdit>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUuid>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QLockFile>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QTemporaryDir>
#include <QRegularExpression>

namespace {
struct Collection {
    const char *id, *title, *destination, *edition, *rights, *digest;
    qint64 bytes;
    bool scripture = false;
};

constexpr Collection collections[] = {
    {"enggnv", "Geneva Bible 1599", "Scriptures", "eBible digital edition, 2024-03-16",
     "eBible.org • Public domain", "85b72aa8e565b8283a85237cfa58148f3a4f34a6c22bc3d61cd2a07104d65ab8", 4475513, true},
    {"engwebpb", "World English Bible British Edition", "Scriptures", "eBible publisher archive, 2026-11-24",
     "eBible.org • Public domain; World English Bible is a trademark",
     "56992a15643e9871f114d0605be3d63045120ae06ecff34d9eab55e97a3b57c3", 4333020, true},
    {"smith", "Smith’s Bible Dictionary", "Dictionary", "CCEL HTML, 1884 print basis",
     "William Smith / CCEL • Public domain", "3ac6d372c2faae9cd2ce904e1872c2aba02f2978e63dfbf1df485201d96b2483", 88354816},
    {"wesley", "Wesley’s Explanatory Notes", "Commentary", "CCEL first ThML edition",
     "John Wesley / CCEL • Public domain", "3ac6d372c2faae9cd2ce904e1872c2aba02f2978e63dfbf1df485201d96b2483", 88354816},
    {"step-greek", "STEP Greek", "Lexicon", "STEPBible revision 5de0a47",
     "STEP Bible and Tyndale House Cambridge • CC BY 4.0",
     "1bb9c63b44ed574ee199f64086a0f3bc284d50b5c5f9fd4b799cb69eea068cde", 10498048},
};

QString directory() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/reviewed-collections";
}

QString destination(const Collection &entry) {
    return directory() + '/' + entry.id + (entry.scripture ? ".vpl" : ".sqlite");
}

QByteArray fileBytes(const QString &path, qint64 maximum) {
    QFile input(path);
    const QFileInfo info(input);
    if (info.isSymLink() || !info.isFile() || info.size() > maximum || !input.open(QIODevice::ReadOnly)) return {};
    const auto bytes = input.read(maximum + 1);
    return bytes.size() <= maximum ? bytes : QByteArray{};
}

QString releaseStateFile(const Collection &entry) {
    return directory() + '/' + entry.id + ".release.json";
}

QJsonObject releaseState(const Collection &entry) {
    return QJsonDocument::fromJson(fileBytes(releaseStateFile(entry), 300 * 1024)).object();
}

QByteArray signedEnvelope(const QJsonObject &state, const QString &slot) {
    return QByteArray::fromBase64(state.value(slot).toString().toLatin1());
}

// A release build may embed the operator's public key. It then takes precedence and the
// per-profile trust prompt is not offered.
QByteArray embeddedKey() {
#ifdef TESTAMENT_CATALOGUE_PUBLIC_KEY
    return QByteArrayLiteral(TESTAMENT_CATALOGUE_PUBLIC_KEY);
#else
    return {};
#endif
}

QByteArray trustedKey() {
    const auto embedded = embeddedKey();
    return embedded.isEmpty() ? QSettings().value("resources/nativeSigningKey").toByteArray() : embedded;
}

NativeRelease installedRelease(const Collection &entry) {
    QString error;
    const auto envelope = signedEnvelope(releaseState(entry), "current");
    return envelope.isEmpty() ? NativeRelease{} : signedNativeRelease(envelope, trustedKey(), entry.id, error);
}

QString releasePath(const Collection &entry, const NativeRelease &release) {
    return directory() + '/' + entry.id + '-' + QString::fromLatin1(release.digest) + (entry.scripture ? ".vpl" : ".sqlite");
}

bool saveReleaseState(const Collection &entry, const QJsonObject &state) {
    if (!QDir().mkpath(directory()) || QFileInfo(releaseStateFile(entry)).isSymLink()) return false;
    QSaveFile target(releaseStateFile(entry));
    const auto bytes = QJsonDocument(state).toJson(QJsonDocument::Compact);
    return target.open(QIODevice::WriteOnly) &&
           target.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) &&
           target.write(bytes) == bytes.size() && target.commit();
}

QString verifyPackage(const QString &path, qint64 bytes, const QByteArray &digest, QIODevice *output = nullptr) {
    QFile input(path);
    const QFileInfo info(input);
    if (info.isSymLink() || !info.isFile() || !input.open(QIODevice::ReadOnly) || input.size() != bytes)
        return QObject::tr("The selected file does not match this edition’s reviewed package size.");
    QCryptographicHash checksum(QCryptographicHash::Sha256);
    qint64 total = 0;
    while (total < bytes) {
        const auto chunk = input.read(qMin(qint64(1024 * 1024), bytes - total));
        if (chunk.isEmpty() || (output && output->write(chunk) != chunk.size()))
            return QObject::tr("Could not read or stage the reviewed package.");
        checksum.addData(chunk);
        total += chunk.size();
    }
    if (!input.atEnd() || checksum.result().toHex() != digest)
        return QObject::tr("The package checksum does not match this reviewed edition.");
    return {};
}

bool sqlitePackageValid(const QString &path, const QString &id) {
    const auto name = QUuid::createUuid().toString();
    bool valid = false;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(path);
        db.setConnectOptions("QSQLITE_OPEN_READONLY");
        if (db.open()) {
            QSqlQuery query(db);
            valid = query.exec("PRAGMA trusted_schema=OFF") && query.exec("PRAGMA quick_check") &&
                    query.next() && query.value(0).toString() == "ok" &&
                    query.exec("PRAGMA foreign_key_check") && !query.next();
            if (valid) {
                if (id == "step-greek") {
                    valid = query.exec("SELECT 1 FROM entries WHERE id LIKE 'G%' LIMIT 1") && query.next() &&
                            query.exec("SELECT 1 FROM entries WHERE id LIKE 'H%' LIMIT 1") && query.next();
                } else {
                    query.prepare("SELECT 1 FROM articles WHERE module=? LIMIT 1");
                    query.addBindValue(id);
                    valid = query.exec() && query.next();
                }
            }
        }
    }
    QSqlDatabase::removeDatabase(name);
    return valid;
}

ScriptureEditionManifest editionManifest(const Collection &entry, const NativeRelease &release) {
    const bool geneva = QString::fromLatin1(entry.id) == "enggnv";
    const QHash<QString, QString> aliases{{"SOL","SNG"},{"EZE","EZK"},{"JOE","JOL"},{"NAH","NAM"},
        {"MAR","MRK"},{"JOH","JHN"},{"PHI","PHP"},{"JAM","JAS"},{"1JO","1JN"},{"2JO","2JN"},{"3JO","3JN"}};
    return {entry.id, QString::fromUtf8(entry.title), release.version ? release.edition : QString::fromUtf8(entry.edition),
        QString::fromUtf8(entry.rights), QString("https://ebible.org/bible/details.php?id=") + entry.id,
        "Courtesy of eBible.org and contributors.",
        QString::fromLatin1(entry.id) + (release.version ? ".vpl" : "_vpl.zip"),
        release.version ? QString::fromLatin1(release.digest) :
            geneva ? "faa35b12d04bdacda78b5b53b35bc241d576c63e5d6cd5bccd99bb337b8f7ade" :
                     "03085e641d0b8a19d930a6f3951f10907af6a366b2ead4044e70956fb79e1de1",
        release.version ? QString::fromLatin1(release.digest) : QString::fromLatin1(entry.digest), aliases,
        release.version ? release.records : geneva ? 31090 : 31103, 66, 1189};
}

QString publishRelease(const Collection &entry, const NativeRelease &release, const QByteArray &envelope,
                       const QString &source) {
    if (!QDir().mkpath(directory())) return QObject::tr("Could not create the collection store.");
    QLockFile lock(directory() + "/collections.lock");
    if (!lock.tryLock()) return QObject::tr("Another collection change is in progress.");
    auto state = releaseState(entry);
    if (release.version <= qMax(1, state.value("highest").toInt()))
        return QObject::tr("The signed release is not newer than a version already installed.");
    if (entry.scripture && (release.records < 1 || release.bytes > 16 * 1024 * 1024))
        return QObject::tr("The signed Scripture package exceeds the verse importer’s limits.");
    const auto staged = releasePath(entry, release);
    if (QFileInfo(staged).isSymLink()) return QObject::tr("The release destination is unavailable.");
    QSaveFile payload(staged);
    if (!payload.open(QIODevice::WriteOnly) ||
        !payload.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner))
        return QObject::tr("Could not stage the signed resource.");
    const auto error = verifyPackage(source, release.bytes, release.digest, &payload);
    if (!error.isEmpty()) return error;
    if (!payload.commit()) return QObject::tr("Could not publish the verified resource bytes.");
    if (entry.scripture) {
        QTemporaryDir scratch(directory() + "/validate-XXXXXX");
        QString validation;
        if (!scratch.isValid() ||
            !publishScriptureEdition(editionManifest(entry, release), fileBytes(staged, release.bytes),
                runtimeResourceRoot() + "/data/scripture/scripture-sprint05-segond.sqlite",
                scratch.filePath("qualified.sqlite"), validation))
            return QObject::tr("The signed verse payload could not be installed. %1").arg(validation);
    } else if (!sqlitePackageValid(staged, entry.id))
        return QObject::tr("The reviewed database does not match the collection schema.");
    state.insert("previous", state.value("current").toString());
    state.insert("current", QString::fromLatin1(envelope.toBase64()));
    state.insert("highest", release.version);
    state.remove("removed");
    if (!saveReleaseState(entry, state)) return QObject::tr("Could not switch the active collection.");
    return {};
}

QString installCollection(const Collection &entry, const QString &source, bool replace = false) {
    if (!QDir().mkpath(directory())) return QObject::tr("Could not create the collection store.");
    QLockFile lock(directory() + "/collections.lock");
    if (!lock.tryLock()) return QObject::tr("Another collection change is in progress.");
    const auto path = destination(entry);
    const QFileInfo target(path);
    if (target.isSymLink() || (target.exists() && !target.isFile()))
        return QObject::tr("The collection destination is unavailable.");
    if (target.exists() && !replace && !releaseState(entry).value("removed").toBool())
        return QObject::tr("This collection is already installed.");
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) ||
        !output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner))
        return QObject::tr("Could not stage the collection.");
    const auto error = verifyPackage(source, entry.bytes, entry.digest, &output);
    if (!error.isEmpty()) return error;
    if (!output.commit()) return QObject::tr("Could not publish the collection.");
    auto state = releaseState(entry);
    if (state.value("removed").toBool()) {
        state.remove("removed");
        if (!saveReleaseState(entry, state)) return QObject::tr("Could not re-enable this collection.");
    }
    return {};
}
}

QString managedCollectionPath(const QString &id) {
    for (const auto &entry : collections) {
        if (id != entry.id) continue;
        const auto state = releaseState(entry);
        if (state.value("removed").toBool()) return {};
        const auto release = installedRelease(entry);
        if (!signedEnvelope(state, "current").isEmpty() && !release.version) return {};
        const QFileInfo file(release.version ? releasePath(entry, release) : destination(entry));
        if (file.isFile() && !file.isSymLink() && file.size() == (release.version ? release.bytes : entry.bytes))
            return file.filePath();
    }
    return {};
}

QString managedScriptureDatabase(const QString &baseline, QString &error) {
    QList<const Collection *> pending;
    for (const auto &entry : collections)
        if (entry.scripture && !managedCollectionPath(entry.id).isEmpty()) pending.append(&entry);
    if (pending.isEmpty()) return baseline;
    QLockFile lock(directory() + "/collections.lock");
    if (!lock.tryLock()) {
        error = QObject::tr("The Scripture collections are busy.");
        return {};
    }
    ScriptureEngine starting;
    if (!starting.open(baseline)) return {};
    QSet<QString> present;
    for (const auto &edition : starting.translations()) present.insert(edition.first);
    QString current = baseline;
    for (const auto *entry : pending) {
        if (present.contains(entry->id)) continue;
        const QString path = managedCollectionPath(entry->id);
        if (path.isEmpty()) continue;
        const auto release = installedRelease(*entry);
        const auto digest = release.version ? release.digest : QByteArray(entry->digest);
        const QFileInfo info(current);
        const auto identity = QString("%1\n%2\n%3\n%4").arg(info.absoluteFilePath())
            .arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch()).arg(QString::fromLatin1(digest));
        const auto key = QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex();
        const auto next = directory() + "/scripture-" + QString::fromLatin1(key) + ".sqlite";
        if (!QFileInfo(next).isFile()) {
            QFile input(path);
            if (!input.open(QIODevice::ReadOnly)) {
                error = QObject::tr("Could not read the installed verse payload.");
                return {};
            }
            const auto manifest = editionManifest(*entry, release);
            if (!publishScriptureEdition(manifest, input.read((release.version ? release.bytes : entry->bytes) + 1), current, next, error)) return {};
        }
        current = next;
    }
    return current;
}

void manageReviewedCollections(QWidget *parent, const std::function<void(const QString &)> &open,
                               const std::function<void()> &scriptureChanged) {
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Reviewed collections"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget;
    auto *details = new QLabel;
    details->setTextFormat(Qt::PlainText);
    details->setWordWrap(true);
    for (const auto &entry : collections) list->addItem(QString::fromUtf8(entry.title));
    layout->addWidget(list);
    layout->addWidget(details);
    auto *controls = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *install = controls->addButton(QObject::tr("Install from file…"), QDialogButtonBox::ActionRole);
    auto *remove = controls->addButton(QObject::tr("Remove…"), QDialogButtonBox::ActionRole);
    auto *verify = controls->addButton(QObject::tr("Check local version"), QDialogButtonBox::ActionRole);
    auto *replace = controls->addButton(QObject::tr("Replace from file…"), QDialogButtonBox::ActionRole);
    bool scripturePending = false;
    auto *updates = new QDialogButtonBox;
    auto *discover = updates->addButton(QObject::tr("Check signed catalogue…"), QDialogButtonBox::ActionRole);
    auto *rollback = updates->addButton(QObject::tr("Roll back release…"), QDialogButtonBox::ActionRole);
    auto *scan = updates->addButton(QObject::tr("Find signed updates…"), QDialogButtonBox::ActionRole);
    scan->setEnabled(nativeSignaturesAvailable());
    discover->setEnabled(nativeSignaturesAvailable());
    auto *go = controls->addButton(QObject::tr("Open"), QDialogButtonBox::ActionRole);
    layout->addWidget(updates);
    layout->addWidget(controls);
    const auto refresh = [&] {
        if (list->currentRow() < 0) return;
        const auto &entry = collections[list->currentRow()];
        const auto installed = managedCollectionPath(entry.id);
        const auto active = installedRelease(entry);
        const auto state = releaseState(entry);
        details->setText(QString("%1\n%2\n%3 bytes • %4").arg(active.version ? active.edition : QString::fromUtf8(entry.edition),
            QString::fromUtf8(entry.rights)).arg(active.version ? active.bytes : entry.bytes)
            .arg(installed.isEmpty() ? QObject::tr("Available from a reviewed local package") :
                active.version ? QObject::tr("Installed signed release %1").arg(active.version) : QObject::tr("Installed bundled release 1")));
        install->setEnabled(installed.isEmpty() && !active.version);
        remove->setEnabled(!installed.isEmpty() || (!state.value("removed").toBool() && QFileInfo(destination(entry)).isFile()));
        verify->setEnabled(!installed.isEmpty());
        const auto bundledFile = QFileInfo(destination(entry));
        const bool repairable = bundledFile.isFile() && !bundledFile.isSymLink() && !state.value("removed").toBool();
        replace->setEnabled(repairable && !active.version);
        if (repairable && installed.isEmpty() && !active.version)
            details->setText(details->text() + "\nThe local bundled file is damaged. Replace it from a verified package.");
        rollback->setEnabled(active.version && !state.value("removed").toBool() &&
                             (!signedEnvelope(state, "previous").isEmpty() || QFileInfo(destination(entry)).isFile()));
        go->setEnabled(!installed.isEmpty() && !entry.scripture);
        if (entry.scripture && scriptureChanged)
            details->setText(details->text() + "\nScripture changes apply when this window closes.");
        else if (entry.scripture)
            details->setText(details->text() + "\nRestart Testament to apply a Scripture collection change.");
    };
    QObject::connect(list, &QListWidget::currentRowChanged, &dialog, refresh);
    QObject::connect(controls, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const auto choosePackage = [&](bool replacing) {
        const auto &entry = collections[list->currentRow()];
        const auto source = QFileDialog::getOpenFileName(&dialog, QObject::tr("Select reviewed collection file"),
                                                         {}, entry.scripture ? "Verse per line (*.txt *.vpl)" : "SQLite (*.sqlite)");
        if (source.isEmpty()) return;
        const auto error = installCollection(entry, source, replacing);
        if (error.isEmpty() && entry.scripture) scripturePending = true;
        if (!error.isEmpty()) QMessageBox::warning(&dialog, dialog.windowTitle(), error);
        refresh();
    };
    QObject::connect(install, &QPushButton::clicked, &dialog, [&] { choosePackage(false); });
    QObject::connect(replace, &QPushButton::clicked, &dialog, [&] { choosePackage(true); });
    QObject::connect(verify, &QPushButton::clicked, &dialog, [&] {
        const auto &entry = collections[list->currentRow()];
        const auto active = installedRelease(entry);
        const bool verified = verifyPackage(managedCollectionPath(entry.id), active.version ? active.bytes : entry.bytes,
            active.version ? active.digest : QByteArray(entry.digest)).isEmpty();
        refresh();
        details->setText(details->text() + (verified ?
            "\nMatches the reviewed version in this catalogue." :
            "\nDoes not match the reviewed version. Replace with a verified package."));
    });
    QObject::connect(scan, &QPushButton::clicked, &dialog, [&] {
        const auto key = trustedKey();
        if (key.isEmpty()) {
            QMessageBox::information(&dialog, dialog.windowTitle(),
                QObject::tr("Pin the publisher key through Check signed catalogue before scanning all collections."));
            return;
        }
        const auto catalogue = QFileDialog::getOpenFileName(&dialog, QObject::tr("Select a signed native catalogue"),
                                                           {}, "JSON (*.json)");
        if (catalogue.isEmpty()) return;
        const auto envelope = fileBytes(catalogue, 96 * 1024);
        QStringList available;
        QString primaryError;
        bool recognized = false;
        for (const auto &entry : collections) {
            QString error;
            const auto release = signedNativeRelease(envelope, key, entry.id, error);
            if (!release.version) {
                if (primaryError.isEmpty()) primaryError = error;
                continue;
            }
            recognized = true;
            if (release.version > qMax(1, releaseState(entry).value("highest").toInt()))
                available << QString("%1 · %2 (%3)").arg(QString::fromUtf8(entry.title), release.edition).arg(release.version);
        }
        QMessageBox result(QMessageBox::Information, QObject::tr("Signed update check"),
            !recognized ? primaryError : available.isEmpty() ? QObject::tr("No newer signed releases in this catalogue.")
            : QObject::tr("Newer signed releases\n%1\n\nSelect a collection and use Check signed catalogue to install it.")
                .arg(available.join('\n')), QMessageBox::Ok, &dialog);
        result.setTextFormat(Qt::PlainText);
        result.exec();
    });
    QObject::connect(discover, &QPushButton::clicked, &dialog, [&] {
        const auto &entry = collections[list->currentRow()];
        const auto catalogue = QFileDialog::getOpenFileName(&dialog, QObject::tr("Select a signed native catalogue"), {}, "JSON (*.json)");
        if (catalogue.isEmpty()) return;
        const auto envelope = fileBytes(catalogue, 96 * 1024);
        auto key = trustedKey();
        const bool newKey = key.isEmpty();
        if (newKey) {
            bool ok = false;
            key = QInputDialog::getText(&dialog, QObject::tr("Trust a catalogue signer"),
                QObject::tr("Enter the 64-character Ed25519 public key obtained directly from the publisher through an independent trusted channel."),
                QLineEdit::Normal, {}, &ok).trimmed().toLatin1().toLower();
            if (!ok || key.isEmpty()) return;
        }
        QString error;
        const auto release = signedNativeRelease(envelope, key, entry.id, error);
        if (!release.version) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), error);
            return;
        }
        if (newKey) {
            const auto fingerprint = QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromHex(key), QCryptographicHash::Sha256).toHex());
            if (QMessageBox::question(&dialog, QObject::tr("Confirm trusted signer"),
                QObject::tr("Trust the publisher key with SHA-256 fingerprint %1 for native catalogues in this profile?").arg(fingerprint),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
            QSettings settings;
            settings.setValue("resources/nativeSigningKey", key);
            settings.sync();
            if (settings.status() != QSettings::NoError) {
                QMessageBox::warning(&dialog, dialog.windowTitle(), QObject::tr("Could not save the trusted signer."));
                return;
            }
        }
        if (release.version <= qMax(1, releaseState(entry).value("highest").toInt())) {
            QMessageBox::information(&dialog, dialog.windowTitle(), QObject::tr("No newer signed release in this catalogue."));
            return;
        }
        QMessageBox question(QMessageBox::Question, QObject::tr("Install signed release"),
            QObject::tr("Verified release %1 • %2. Choose the matching local package?").arg(release.version).arg(release.edition),
            QMessageBox::Yes | QMessageBox::No, &dialog);
        question.setTextFormat(Qt::PlainText);
        question.setDefaultButton(QMessageBox::No);
        if (question.exec() != QMessageBox::Yes) return;
        const auto package = QFileDialog::getOpenFileName(&dialog, QObject::tr("Select matching signed resource package"));
        if (package.isEmpty()) return;
        error = publishRelease(entry, release, envelope, package);
        if (!error.isEmpty()) QMessageBox::warning(&dialog, dialog.windowTitle(), error);
        else if (entry.scripture) scripturePending = true;
        refresh();
    });
    QObject::connect(rollback, &QPushButton::clicked, &dialog, [&] {
        const auto &entry = collections[list->currentRow()];
        if (QMessageBox::question(&dialog, dialog.windowTitle(), QObject::tr("Restore the prior installed release?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        QLockFile lock(directory() + "/collections.lock");
        if (!lock.tryLock()) return;
        auto state = releaseState(entry);
        const auto previous = signedEnvelope(state, "previous");
        QString error;
        const auto release = signedNativeRelease(previous, trustedKey(), entry.id, error);
        if (!previous.isEmpty() && (!release.version ||
            !verifyPackage(releasePath(entry, release), release.bytes, release.digest).isEmpty())) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), QObject::tr("The prior release could not be verified."));
            return;
        }
        state.insert("current", state.value("previous").toString());
        state.remove("previous");
        if (!saveReleaseState(entry, state))
            QMessageBox::warning(&dialog, dialog.windowTitle(), QObject::tr("Could not switch to the prior release."));
        else if (entry.scripture) scripturePending = true;
        refresh();
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
        if (QMessageBox::question(&dialog, dialog.windowTitle(), QObject::tr("Remove this installed collection?"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        QLockFile lock(directory() + "/collections.lock");
        const auto &entry = collections[list->currentRow()];
        bool removed = false;
        if (lock.tryLock()) {
            auto state = releaseState(entry);
            if (state.value("current").toString().isEmpty() && state.isEmpty()) removed = QFile::remove(destination(entry));
            else {
                state.insert("removed", true);
                state.remove("current");
                state.remove("previous");
                removed = saveReleaseState(entry, state);
            }
        }
        if (!removed) QMessageBox::warning(&dialog, dialog.windowTitle(), QObject::tr("Could not remove the installed collection."));
        else if (entry.scripture) scripturePending = true;
        refresh();
    });
    QObject::connect(go, &QPushButton::clicked, &dialog, [&] { dialog.accept(); });
    list->setCurrentRow(0);
    const auto result = dialog.exec();
    if (scripturePending && scriptureChanged) scriptureChanged();
    if (result == QDialog::Accepted) open(collections[list->currentRow()].id);
}
