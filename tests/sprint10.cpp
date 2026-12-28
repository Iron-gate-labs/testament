#include <QAbstractButton>
#include "fellowshipworkspace.h"
#include "mailworkspace.h"
#include "mediaworkspace.h"
#include "scriptureengine.h"
#include "mailtransport.h"
#include "imapmailbox.h"
#include "testamenticon.h"
#include <QDirIterator>
#include <QSqlDatabase>
#include <QFileInfo>
#include <QJsonDocument>
#include "referenceworks.h"
#include "hebrewworkspace.h"
#include "atlasworkspace.h"
#include "mailoauth.h"
#include "nativecatalogue.h"
#include <QSettings>
#include "mailmime.h"
#include "newscache.h"
#include "modulestore.h"
#include "irchistory.h"
#include "pop3receive.h"
#include "reviewedcollections.h"
#include "transferqueue.h"
#include "bbsworkspace.h"
#include <QKeyEvent>
#include <QElapsedTimer>

#include <QApplication>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QComboBox>
#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <iostream>

template <typename T>
T *named(QWidget &parent, const QString &label) {
    for (auto *widget : parent.findChildren<T *>())
        if (widget->accessibleName() == label || widget->text() == label) return widget;
    return nullptr;
}

QListWidget *namedList(QWidget &widget, const QString &name) {
    for (auto *list : widget.findChildren<QListWidget *>())
        if (list->accessibleName() == name) return list;
    return nullptr;
}

void chooseFile(const QString &path) {
    QTimer::singleShot(0, qApp, [path] {
        if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
            dialog->selectFile(path);
            QMetaObject::invokeMethod(dialog, "accept");
        }
    });
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.value(1) == "--probe-release" && args.size() == 3) {
        // Release tooling: open each staged resource through the same classes the workspaces use
        // and print what a user would see. Output lines: RESOURCE <kind> <id> <detail>.
        const QString root = args.at(2);
        std::cout << std::unitbuf;
        ScriptureEngine engine;
        if (!engine.open(root + "/data/scripture/scripture.sqlite")) { std::cout << "MISSING scripture\n"; return 1; }
        for (const auto &translation : engine.translationInfo()) {
            const auto john = engine.passage(translation.id, engine.reference("John 3:16"));
            const auto genesis = engine.passage(translation.id, engine.reference("Gen 1:1"));
            const int verses = engine.search({"John 3:16", translation.id, {}, {}}).total +
                               engine.search({"Gen 1:1", translation.id, {}, {}}).total;
            std::cout << "RESOURCE scripture " << translation.id.toStdString() << ' '
                      << (verses ? "readable" : "unreadable") << ' ' << translation.name.toStdString()
                      << (john.verses.isEmpty() && genesis.verses.isEmpty() ? " (no John 3:16 or Gen 1:1)" : "") << '\n';
        }
        auto count = [&](const QString &path, const QString &sql) {
            if (!QFileInfo(path).isFile()) return QList<QPair<QString,int>>{};
            auto db = QSqlDatabase::addDatabase("QSQLITE", path);
            db.setConnectOptions("QSQLITE_OPEN_READONLY");
            db.setDatabaseName(path);
            QList<QPair<QString,int>> rows;
            if (db.open()) {
                QSqlQuery query(db);
                if (query.exec(sql)) while (query.next()) rows.append({query.value(0).toString(), query.value(1).toInt()});
            }
            return rows;
        };
        for (const auto &[edition, n] : count(root + "/data/datasets/strongs-lexicon.sqlite",
                                             "SELECT edition,count(*) FROM entries GROUP BY 1"))
            std::cout << "RESOURCE lexicon " << edition.toStdString() << ' ' << n << " entries\n";
        for (const auto &[module, n] : count(root + "/data/datasets/ccel-reference.sqlite",
                                            "SELECT module,count(*) FROM articles GROUP BY 1")) {
            const auto chapter = listArticles(root + "/data/datasets/ccel-reference.sqlite", module, {}, "JHN", 3);
            std::cout << "RESOURCE reference " << module.toStdString() << ' ' << n << " articles, John 3 "
                      << (chapter.isEmpty() ? "absent" : "present") << '\n';
        }
        for (const auto &[kind, n] : count(root + "/data/datasets/openbible-connections.sqlite",
                                          "SELECT 'relationships',count(*) FROM relationships"))
            std::cout << "RESOURCE connections openbible " << n << ' ' << kind.toStdString() << '\n';
        if (QFileInfo(root + "/data/datasets/openbible-atlas.sqlite").isFile()) {
            AtlasWorkspace atlas(root + "/data/datasets/openbible-atlas.sqlite",
                                 root + "/resources/research/natural-earth-coastline.json", nullptr);
            std::cout << "RESOURCE atlas openbible " << (atlas.hasPlaces("ACT", 9) ? "Acts 9 places present" : "no places") << '\n';
        }
        if (QFileInfo(root + "/resources/sources/oshb/Ruth.xml").isFile()) {
            HebrewWorkspace hebrew(root + "/resources/sources/oshb/Ruth.xml", nullptr);
            std::cout << "RESOURCE hebrew oshb " << (hebrew.available() ? "Ruth readable" : "unreadable") << '\n';
        }
        QFile excerpts(root + "/resources/research/scripture-excerpts-06i.json");
        if (excerpts.open(QIODevice::ReadOnly))
            std::cout << "RESOURCE excerpts genealogies-chronicles "
                      << (QJsonDocument::fromJson(excerpts.readAll()).isNull() ? "invalid" : "readable") << '\n';
        if (QFileInfo(root + "/resources/research/natural-earth-coastline.json").isFile())
            std::cout << "RESOURCE map natural-earth-coastline present\n";
        QDirIterator packs(root + "/packs", {"*.tpack"}, QDir::Files, QDirIterator::Subdirectories);
        while (packs.hasNext()) {
            // Install each shipped pack into a throwaway Library store, as Library → Install text pack does.
            const auto path = packs.next();
            QTemporaryDir library;
            ModuleStore store(library.path());
            const bool installed = store.installPack(path);
            int withNotice = 0;
            const auto modules = store.installed();
            for (const auto &module : modules) {
                QFile payload(QDir(module.directory).filePath(module.payload));
                if (payload.open(QIODevice::ReadOnly) && payload.read(4096).contains("This eBook is for the use of anyone anywhere")) ++withNotice;
            }
            std::cout << "RESOURCE pack " << QFileInfo(path).completeBaseName().toStdString() << ' '
                      << (installed ? "installable" : ("rejected: " + store.error()).toStdString()) << ", "
                      << modules.size() << " resources, " << withNotice << " with the Project Gutenberg notice\n";
        }
        return 0;
    }
    if (args.value(1) == "--export-icon" && args.size() == 4) {
        // Release tooling: render the application's existing painted icon for the desktop entry.
        const int size = args.at(3).toInt();
        const auto image = testamentIcon().pixmap(18, 18).toImage().scaled(size, size, Qt::KeepAspectRatio, Qt::FastTransformation);
        return size >= 16 && size <= 512 && image.save(args.at(2), "PNG") ? 0 : 1;
    }
    if (args.value(1) == "--imap-international") {
        int failures = 0;
        auto check = [&](bool ok, const char *name) {
            std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
            failures += !ok;
        };
        using namespace ImapMailbox;
        const QString german = QString::fromUtf8("Entwürfe"), japanese = QString::fromUtf8("日本語"),
                      mixed = QString::fromUtf8("Archiv/Gesendete Objekte/Ŝablono"), emoji = QString::fromUtf8("Notes 📖");
        check(encodeUtf7(german) == "Entw&APw-rfe" && encodeUtf7(japanese) == "&ZeVnLIqe-" &&
              encodeUtf7("Q&A") == "Q&-A" && encodeUtf7("INBOX") == "INBOX", "RFC 3501 modified UTF-7 encoding");
        bool ok = false;
        check(decodeUtf7("Entw&APw-rfe", &ok) == german && ok && decodeUtf7("&ZeVnLIqe-") == japanese &&
              decodeUtf7(encodeUtf7(emoji)) == emoji && decodeUtf7(encodeUtf7(mixed)) == mixed &&
              decodeUtf7("Q&-A") == "Q&A", "modified UTF-7 decoding including surrogate pairs");
        for (const auto bad : {QByteArray("&AGE-"), QByteArray("&APw"), QByteArray("&APw-&AOQ-"), QByteArray("&A-"),
                               QByteArray("&2D0-"), QByteArray("&APx-"), QByteArray("Entw\xc3\xbcrfe")}) {
            decodeUtf7(bad, &ok);
            check(!ok, ("rejects malformed or non-canonical " + bad.toHex()).constData());
        }
        check(display("Entw&APw-rfe") == german && display("Q&A") == "Q&A" && display("Projects/Reading") == "Projects/Reading",
              "display decodes stored names and preserves legacy spellings");
        check(fromDisplay(german) == "Entw&APw-rfe" && fromDisplay("Entw&APw-rfe") == "Entw&APw-rfe" &&
              fromDisplay("Q&A") == "Q&-A" && fromDisplay(QString::fromUtf8("Bad\u202Ename")).isEmpty(),
              "typed names are encoded once and copied wire names are not double encoded");
        check(toWire("Entw&APw-rfe", false) == "Entw&APw-rfe" && toWire("Entw&APw-rfe", true) == german.toUtf8() &&
              toWire("INBOX", true) == "INBOX", "wire names follow the negotiated mode");
        check(fromWire(german.toUtf8(), true, &ok) == "Entw&APw-rfe" && ok &&
              fromWire("Entw&APw-rfe", false, &ok) == "Entw&APw-rfe" && ok &&
              fromWire("Entw\xc3\xbcrfe", false, &ok).isEmpty() && !ok &&
              fromWire("bad\xff", true, &ok).isEmpty() && !ok, "listed names normalize to one stored identity");
        check(validImapMailbox("Entw&APw-rfe") && validImapMailbox(QString::fromLatin1(encodeUtf7(mixed))) &&
              !validImapMailbox("Entw&APw") && validImapMailbox("Projects/Reading") && validImapMailbox("[Gmail]/Sent Mail") &&
              international("Entw&APw-rfe") && !international("Q&-A") && !international("INBOX"),
              "transport accepts canonical international names and keeps ASCII names unchanged");
        const auto roles = suggestMailboxRoles({"INBOX", "INBOX.Sent", "Entw&APw-rfe", "[Gmail]/Spam", "Papierkorb",
                                                "Deleted Items", "Archive", "Projects/Reading"});
        check(roles.value("sent") == QStringList{"INBOX.Sent"} && roles.value("drafts") == QStringList{"Entw&APw-rfe"} &&
              roles.value("junk") == QStringList{"[Gmail]/Spam"} && !roles.contains("trash") &&
              roles.value("archive") == QStringList{"Archive"}, "conventional and localized folder names suggest roles only when unambiguous");
        return failures ? 1 : 0;
    }
    if (args.value(1) == "--oauth" && args.size() == 4) {
        const auto tokens = exchangeMailRefreshToken(QUrl("https://localhost:" + args.at(2) + "/token"),
            "fixture-id", "fixture-secret", "refresh+example", nullptr, args.at(3).toUtf8());
        return tokens.access == "access-fixture" && tokens.rotatedRefresh == "rotated-fixture" ? 0 : 1;
    }
    if (args.value(1) == "--oauth-code" && args.size() == 4) {
        const auto provider = mailOAuthProvider("imap.gmail.com","imap");
        const auto consent = prepareMailConsent(provider, "fixture-id", 6512, "fixture+mail@example.invalid");
        const auto callback = "/oauth/callback?state=" + consent.state + "&code=fixture%2Bcode";
        const auto code = mailConsentCode(consent, callback);
        if (consent.verifier.size() != 43 || consent.state.size() != 43 || code != "fixture+code" ||
            !consent.authorization.toEncoded().contains("code_challenge_method=S256") ||
            !consent.authorization.toEncoded().contains("login_hint=fixture%2Bmail%40example.invalid") ||
            !mailConsentCode(consent, callback + "&state=override").isEmpty() ||
            !mailConsentCode(consent, callback + "&code=second").isEmpty() ||
            !mailConsentCode(consent, "/oauth/callback?state=wrong&code=fixture").isEmpty()) return 1;
        const auto tokens = exchangeMailAuthorizationCode(QUrl("https://localhost:" + args.at(2) + "/token"),
            "fixture-id", {}, code, consent, nullptr, args.at(3).toUtf8());
        return tokens.access == "access-fixture" && tokens.rotatedRefresh == "rotated-fixture" ? 0 : 1;
    }
    if (args.value(1) == "--local-playlist") {
        QTemporaryDir profile;
        if (!profile.isValid()) return 2;
        app.setOrganizationName("Testament Fixtures");
        app.setApplicationName("Local Playlist");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,profile.path());
        const auto write = [&](const QString &name, const QByteArray &bytes) {
            QFile file(profile.filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
        };
        if (!write("Audio #1.wav", "fixture") || !write("Audio 2.ogg", "fixture") ||
            !write("Selection.m3u8", "#EXTM3U\nAudio #1.wav\nAudio 2.ogg\nAudio #1.wav\n")) return 2;
        ScriptureEngine scripture;
        MediaWorkspace media(scripture,nullptr);
        const auto action = [&](const QString &name) -> QAction * {
            for (auto *item : media.findChildren<QAction *>())
                if (item->text() == name) return item;
            return nullptr;
        };
        auto *import = action("Import local playlist…");
        auto *output = action("Export current playlist…");
        if (!import || !output) return 2;
        chooseFile(profile.filePath("Selection.m3u8"));
        import->trigger();
        const auto imported=QSettings().value("media/playlists").toMap().value("Selection").toStringList();
        if (imported.size()!=3 || imported.at(0)!=imported.at(2) || imported.at(0)==imported.at(1)) return 1;
        chooseFile(profile.filePath("Export.m3u8"));
        output->trigger();
        QFile exported(profile.filePath("Export.m3u8"));
        if (!exported.open(QIODevice::ReadOnly)) return 1;
        const auto first=QUrl::fromLocalFile(profile.filePath("Audio #1.wav")).toEncoded();
        const auto second=QUrl::fromLocalFile(profile.filePath("Audio 2.ogg")).toEncoded();
        if (exported.readAll() != "#EXTM3U\n"+first+'\n'+second+'\n'+first+'\n') return 1;
        auto *trackList = namedList(media,"Playlist tracks");
        auto *moveTrack = action("Move track up");
        if (!trackList || !moveTrack || trackList->count()!=3) return 1;
        trackList->setCurrentRow(2);
        moveTrack->trigger();
        const auto reordered = QSettings().value("media/playlists").toMap().value("Selection").toStringList();
        if (reordered != QStringList{imported.at(0),imported.at(0),imported.at(1)}) return 1;
        std::cout << "PASS M3U8 imports and exports ordered local tracks and repetitions\n";
        return 0;
    }
    if (args.value(1) == "--custom-folders") {
        QTemporaryDir profile;
        if (!profile.isValid()) return 2;
        qputenv("XDG_DATA_HOME",profile.filePath("data").toUtf8());
        qputenv("XDG_CONFIG_HOME",profile.filePath("config").toUtf8());
        app.setOrganizationName("Testament Fixtures");
        app.setApplicationName("Custom Folders");
        const QString id = "45381b99-2d31-42ec-ba60-35eaa341e8d2";
        const auto accountKey = "mail/accounts/" + id + "/";
        QSettings settings;
        settings.setValue(accountKey + "label","Fixture");
        settings.setValue(accountKey + "imapHost","localhost");
        settings.setValue(accountKey + "folders",QStringList{"INBOX","","","","","","","Projects/Reading"});
        settings.sync();
        const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/mail";
        if (!QDir().mkpath(directory)) return 2;
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE","v5-fixture");
            db.setDatabaseName(directory + "/mail.sqlite");
            if (!db.open()) return 2;
            QSqlQuery query(db);
            if (!query.exec("CREATE TABLE messages(id INTEGER PRIMARY KEY,folder INTEGER NOT NULL CHECK(folder BETWEEN 0 AND 6),"
                            "sender TEXT NOT NULL,recipient TEXT NOT NULL,subject TEXT NOT NULL,body TEXT NOT NULL,"
                            "raw BLOB NOT NULL,digest BLOB,unread INTEGER NOT NULL,account TEXT NOT NULL,delivery TEXT NOT NULL, "
                            "UNIQUE(account,folder,digest))") ||
                !query.exec("INSERT INTO messages VALUES(12,4,'sender','','Uncertain','Existing',x'00',NULL,0,'','uncertain')") ||
                !query.exec("CREATE TABLE imap_item(scope TEXT NOT NULL, validity INTEGER NOT NULL, uid INTEGER NOT NULL, "
                            "message_id INTEGER NOT NULL, flagged INTEGER NOT NULL, PRIMARY KEY(scope,validity,uid))") ||
                !query.exec("INSERT INTO imap_item VALUES('old-scope',3,9,12,1)") ||
                !query.exec("CREATE TABLE imap_cursor(scope TEXT PRIMARY KEY, validity INTEGER NOT NULL, last_uid INTEGER NOT NULL)") ||
                !query.exec("INSERT INTO imap_cursor VALUES('old-scope',3,9)") ||
                !query.exec("CREATE TABLE imap_pending(scope TEXT NOT NULL, validity INTEGER NOT NULL, uid INTEGER NOT NULL, "
                            "flagged INTEGER NOT NULL, enabled INTEGER NOT NULL, PRIMARY KEY(scope,validity,uid,flagged))") ||
                !query.exec("CREATE TABLE imap_removed(message_id INTEGER PRIMARY KEY, removed TEXT NOT NULL)") ||
                !query.exec("PRAGMA user_version=5")) return 2;
        }
        QSqlDatabase::removeDatabase("v5-fixture");
        MailWorkspace mail(nullptr);
        mail.show();
        app.processEvents();
        auto *accounts = mail.findChild<QComboBox *>();
        auto *folders = namedList(mail,"Local mail folders");
        if (!accounts || !folders) return 2;
        accounts->setCurrentIndex(accounts->findData(id));
        if (folders->count() != 8 || folders->item(7)->text() != "Projects/Reading") {
            std::cerr << "Custom folder count " << folders->count() << ", account index " << accounts->currentIndex() << '\n';
            return 1;
        }
        int status = 1;
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE","v6-fixture");
            db.setDatabaseName(directory + "/mail.sqlite");
            if (!db.open()) return 2;
            QSqlQuery query(db);
            if (query.exec("SELECT delivery FROM messages WHERE id=12 AND folder=4") && query.next() &&
                query.value(0).toString() == "uncertain" &&
                query.exec("SELECT last_uid FROM imap_cursor WHERE scope='old-scope'") && query.next() &&
                query.value(0).toInt() == 9) {
                query.prepare("INSERT INTO messages VALUES(13,7,'sender','','Mapped message','Body',x'00',NULL,1,?,'')");
                query.addBindValue(id);
                if (query.exec() && query.exec("PRAGMA integrity_check") && query.next() && query.value(0).toString() == "ok") status = 0;
            }
        }
        QSqlDatabase::removeDatabase("v6-fixture");
        folders->setCurrentRow(7);
        auto *messages = namedList(mail,"Messages");
        if (status || !messages || messages->count() != 1 || messages->item(0)->text() != "Mapped message") {
            std::cerr << "Custom folder SQL status " << status << ", rows " << (messages ? messages->count() : -1)
                      << ", folder " << folders->currentRow() << ", account " << accounts->currentData().toString().toStdString() << '\n';
            for (const auto *label : mail.findChildren<QLabel *>()) std::cerr << label->text().toStdString() << '\n';
            return 1;
        }
        QAction *unmap = nullptr;
        for (auto *action : mail.findChildren<QAction *>())
            if (action->text() == "Unmap selected custom IMAP folder…") unmap = action;
        if (!unmap) return 1;
        QTimer::singleShot(0,&mail,[] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                box->button(QMessageBox::Yes)->click();
        });
        unmap->trigger();
        if (!folders->item(7)->text().contains("cached only") || messages->count() != 1 ||
            !settings.value(accountKey+"folders").toStringList().value(7).isEmpty() ||
            settings.value(accountKey+"cachedFolderLabels").toMap().value("7").toString() != "Projects/Reading")
            return 1;
        accounts->setCurrentIndex(0);
        if (folders->count() != 7) return 1;
        std::cout << "PASS account-scoped unmapping keeps cached mail and legacy uncertain Outbox\n";
        return 0;
    }
    if (args.value(1) == "--signed-catalogue" && args.size() == 5) {
        QTemporaryDir profile;
        if (!profile.isValid()) return 2;
        qputenv("XDG_DATA_HOME", profile.filePath("data").toUtf8());
        qputenv("XDG_CONFIG_HOME", profile.filePath("config").toUtf8());
        app.setOrganizationName("Testament Fixtures");
        app.setApplicationName("Signed Catalogue");
        app.setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto key = args.at(2).toLatin1();
        const auto catalogue = args.at(3);
        QFile source(catalogue);
        if (!source.open(QIODevice::ReadOnly)) return 2;
        const auto envelope = source.readAll();
        QString error;
        auto bad = key;
        bad[0] = bad.at(0) == '0' ? '1' : '0';
        if (signedNativeRelease(envelope, bad, "smith", error).version ||
            signedNativeRelease(envelope, key, "smith", error).version != 2) return 1;
        QSettings().setValue("resources/nativeSigningKey", key);
        QWidget owner;
        const auto review = [&](const QString &action, bool installing) {
            const auto approve = [] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    if (auto *button = box->button(QMessageBox::Yes)) button->click();
            };
            QTimer::singleShot(0, &owner, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog) return;
                dialog->findChild<QListWidget *>()->setCurrentRow(2);
                if (installing) chooseFile(args.at(4));
                else if (action.startsWith("Roll")) QTimer::singleShot(0, &owner, approve);
                else {
                    QTimer::singleShot(0, &owner, [&, approve] {
                        auto *file = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                        if (!file) return;
                        QTimer::singleShot(0, &owner, [&, approve] {
                            QTimer::singleShot(0, &owner, [&] {
                                if (auto *package = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                                    QTimer::singleShot(0, &owner, [] {
                                        if (auto *warning = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                                            warning->accept();
                                    });
                                    package->selectFile(args.at(4));
                                    QMetaObject::invokeMethod(package, "accept");
                                }
                            });
                            approve();
                        });
                        file->selectFile(catalogue);
                        QMetaObject::invokeMethod(file, "accept");
                    });
                }
                if (auto *button = named<QPushButton>(*dialog, action); button && button->isEnabled()) button->click();
                dialog->reject();
            });
            manageReviewedCollections(&owner, [](const QString &) {});
        };
        bool scanListedNewer = false;
        QTimer::singleShot(0, &owner, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            QTimer::singleShot(0, &owner, [&] {
                auto *file = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                if (!file) return;
                QTimer::singleShot(0, &owner, [&] {
                    if (auto *result = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                        scanListedNewer = result->text().contains("Signed fixture");
                        result->accept();
                    }
                });
                file->selectFile(catalogue);
                QMetaObject::invokeMethod(file, "accept");
            });
            if (auto *button = named<QPushButton>(*dialog, "Find signed updates…")) button->click();
            dialog->reject();
        });
        manageReviewedCollections(&owner, [](const QString &) {});
        if (!scanListedNewer || !managedCollectionPath("smith").isEmpty()) return 1;
        std::cout << "PASS scan lists trusted updates without activating content\n";
        review("Install from file…", true);
        const auto bundled = managedCollectionPath("smith");
        if (bundled.isEmpty()) return 1;
        review("Check signed catalogue…", false);
        const auto updated = managedCollectionPath("smith");
        if (updated.isEmpty() || updated == bundled) return 1;
        review("Roll back release…", false);
        if (managedCollectionPath("smith") != bundled) return 1;
        std::cout << "PASS signature rejects the wrong key, signed upgrade and atomic pointer rollback\n";
        return 0;
    }
    if (args.value(1) == "--cathedral-mail-settings") {
        QTemporaryDir profile;
        if (!profile.isValid()) return 2;
        qputenv("XDG_DATA_HOME", profile.filePath("data").toUtf8());
        qputenv("XDG_CONFIG_HOME", profile.filePath("config").toUtf8());
        app.setOrganizationName("Testament Fixtures");
        app.setApplicationName("Cathedral Mail Settings");
        const QString id("ffffffff-1234-4567-8901-123456789abc");
        const auto prefix = "mail/accounts/" + id + '/';
        QSettings settings;
        settings.setValue(prefix + "label", "Mailbox fixture");
        settings.setValue(prefix + "address", "fixture@example.invalid");
        settings.setValue(prefix + "imapHost", "imap.gmail.com");
        settings.setValue(prefix + "smtpHost", "smtp.gmail.com");
        settings.setValue(prefix + "folders", QStringList{"INBOX"});
        MailWorkspace mail(nullptr);
        auto *accounts = mail.findChild<QComboBox *>();
        if (!accounts || accounts->findData(id) < 0) return 2;
        accounts->setCurrentIndex(accounts->findData(id));
        const auto trigger = [&](const QString &label) {
            for (auto *action : mail.findChildren<QAction *>())
                if (action->text() == label) { action->trigger(); return true; }
            return false;
        };
        QTimer::singleShot(0, &mail, [] {
            if (auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                dialog->setIntValue(15);
                dialog->accept();
            }
        });
        if (!trigger("All-folder sync schedule…")) return 2;
        const auto *schedule = mail.findChild<QTimer *>("imapSessionSchedule");
        if (QSettings().value(prefix + "syncMinutes").toInt() != 15 || !schedule || schedule->isActive()) return 1;
        QTimer::singleShot(0, &mail, [] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                dialog->findChild<QLineEdit *>()->setText("fixture-client-id");
                dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
            }
        });
        if (!trigger("Configure OAuth application…")) return 2;
        const auto provider = mailOAuthProvider("imap.gmail.com", "imap");
        if (QSettings().value("mail/oauthClients/" + id + '/' + provider.name).toString() != "fixture-client-id")
            return 1;
        std::cout << "PASS account settings persist schedule and client ID without starting the network timer\n";
        return 0;
    }
    if (args.value(1) == "--local-completion") {
        QTemporaryDir root;
        if (!root.isValid()) return 2;
        int failures = 0;
        const auto check = [&](bool ok, const char *label) {
            std::cout << (ok ? "PASS " : "FAIL ") << label << '\n';
            failures += !ok;
        };
        const QString subject = QStringLiteral("Étude biblique — ") + QStringLiteral("Καλημέρα ").repeated(12) + QStringLiteral("📖");
        const auto encoded = encodeMailSubject(subject);
        const auto roundtrip = decodeMailText("From: fixture@example.invalid\r\nSubject: " + encoded +
                                             "\r\n\r\nLocal body.");
        check(roundtrip && roundtrip->subject == subject && encoded.contains("\r\n "),
              "folded UTF-8 encoded subject round-trips");
        const auto mixed = decodeMailText(
            "From: fixture@example.invalid\r\nContent-Type: multipart/mixed; boundary=note\r\n\r\n"
            "--note\r\nContent-Type: text/plain\r\n"
            "Content-Disposition: inline; filename*=UTF-8''readme.txt\r\n\r\n"
            "Attachment excerpt\r\n--note\r\n\r\nActual message body.\r\n--note--\r\n");
        check(mixed && mixed->body.trimmed() == "Actual message body.",
              "headerless MIME body is readable and named inline attachment stays out of the body");
        const auto filename = mailAttachmentParameter(QStringLiteral("Étude biblique.txt"));
        const auto attachment = decodeNewsAttachment("Content-Disposition: attachment; " + filename +
            "\nContent-Transfer-Encoding: base64\n\nYWJj\n");
        check(attachment.isValid() && attachment.filename == QStringLiteral("Étude biblique.txt") &&
              attachment.bytes == "abc" && mailAttachmentParameter("../unsafe").isEmpty(),
              "UTF-8 attachment names round-trip and unsafe names are refused");

        const auto related = decodeMailText(
            "From: fixture@example.invalid\nContent-Type: multipart/related; boundary=r; start=\"<root>\"\n\n"
            "--r\nContent-Type: text/plain\nContent-ID: <decoy>\n\nRelated text resource\n"
            "--r\nContent-Type: text/html\nContent-ID: <root>\n\n<p>Actual related body</p>\n--r--\n");
        check(related && related->body.contains("Actual related body") && !related->body.contains("Related text resource"), "MIME related root takes priority over text resources");

        const QByteArray nestedMail =
            "From: fixture@example.invalid\r\nContent-Type: multipart/mixed; boundary=outer\r\n\r\n"
            "--outer\r\nContent-Type: multipart/related; boundary=inner\r\n\r\n"
            "--inner\r\nContent-Type: text/html; charset=windows-1252\r\n"
            "Content-Transfer-Encoding: quoted-printable\r\n\r\n<p>Primary =93body=94</p>\r\n"
            "--inner\r\nContent-Type: image/png; name=\"=?ISO-8859-1?Q?caf=E9.png?=\"\r\n"
            "Content-Disposition: inline\r\nContent-Transfer-Encoding: base64\r\n\r\nYWJj\r\n"
            "--inner--\r\n--outer\r\nContent-Type: text/plain\r\n\r\nSecondary text\r\n--outer--\r\n";
        const auto nestedText = decodeMailText(nestedMail);
        const auto inlineFile = decodeNewsAttachment(nestedMail,0,nullptr,1536*1024,true);
        check(nestedText && nestedText->body.contains(QStringLiteral("Primary “body”")) &&
              !nestedText->body.contains("Secondary text"), "nested MIME keeps its primary body and Windows-1252 text");
        check(inlineFile.isValid() && inlineFile.filename == QStringLiteral("café.png") && inlineFile.bytes == "abc" &&
              !decodeNewsAttachment(nestedMail).isValid(), "Mail alone stages safe named inline attachments and RFC 2047 filenames");

        PersonalStore study;
        check(study.open(root.filePath("study.sqlite")) && study.createCollection("First") &&
              study.createCollection("Second"), "create isolated Study collections");
        const auto collections = study.collections();
        if (collections.size() != 2) return 2;
        const auto first = collections.at(0).first, second = collections.at(1).first;
        check(study.save({0,"collection",{"engwebp","JHN",1},"Passage",first}) &&
              !study.removeEmptyCollection(first), "a nonempty collection cannot be removed");
        const auto entries = study.entries("collection",{},{},first);
        if (entries.size() != 1) return 2;
        check(study.moveCollectionEntry(entries.first().id,second) && study.removeEmptyCollection(first) &&
              study.entries("collection",{},{},second).size() == 1, "moving a passage keeps it and permits removing its empty source");
        check(study.removeEntry(entries.first().id,"collection") && study.removeEmptyCollection(second),
              "removing a selected Study entry releases its collection");

        Terminal modes;
        modes.feed("\x1b[3;6r\x1b[?6h\x1b[2;80H\x1b[?7lAB");
        check(modes.cursorY() == 3 && modes.line(3).at(79).ch == u'B',
              "DEC origin positions within scroll margins and disabled wrap overwrites the last cell");
        modes.feed("\x1b[?7hCD\x1b[?6l");
        check(modes.line(3).at(79).ch == u'C' && modes.line(4).at(0).ch == u'D' && modes.cursorY() == 0,
              "DEC wrap resumes and resetting origin returns to the absolute home row");

        Terminal screen;
        screen.feed("Header\x1b[2;4r\x1b[2;1HSecond\x1b[3;1HThird\x1b[4;1HFourth"
                    "\x1b[5;1HFooter\x1b[4;1H\n");
        const auto regionRows = screen.visibleText().split('\n');
        check(regionRows.at(0) == "Header" && regionRows.at(1) == "Third" && regionRows.at(2) == "Fourth" &&
              regionRows.at(3).isEmpty() && regionRows.at(4) == "Footer" && screen.scrollback() == 0,
              "ANSI scroll margins keep fixed BBS headers and footers intact");
        screen.feed("\x1b[3;2H\x1b[2P\x1b[2@");
        check(screen.visibleText().split('\n').at(2) == "F  rth", "ANSI delete and insert characters stay in the active row");

        Terminal terminal;
        TerminalView view(terminal, nullptr);
        QByteArray wire;
        view.transmit = [&](const QByteArray &bytes) { wire += bytes; };
        QKeyEvent interrupt(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier);
        QApplication::sendEvent(&view, &interrupt);
        QKeyEvent end(QEvent::KeyPress, Qt::Key_End, Qt::NoModifier);
        QApplication::sendEvent(&view, &end);
        check(wire == QByteArray("\x03\x1b[F"), "BBS forwards Ctrl+C and ANSI navigation keys");

        const auto input = root.filePath("loopback-note.txt");
        QFile original(input);
        if (!original.open(QIODevice::WriteOnly) || original.write("verified resource") != 17) return 2;
        original.close();
        TransferQueue queue(root.filePath("staging"));
        const auto id = queue.addLocal(input);
        if (id.isEmpty() || !queue.start(id)) return 2;
        QElapsedTimer wait;
        wait.start();
        while (queue.activeCount() && wait.elapsed() < 2000) app.processEvents();
        const auto exportPath = root.filePath("copy.txt");
        const auto cancelled = root.filePath("cancelled.txt");
        const auto staged = queue.verifiedPath(id);
        check(!staged.isEmpty() && queue.saveVerifiedCopy(id, exportPath).isEmpty(), "verified download publishes a local file copy");
        QFile exported(exportPath);
        check(exported.open(QIODevice::ReadOnly) && exported.readAll() == "verified resource" &&
              !queue.saveVerifiedCopy(id, exportPath).isEmpty(), "copy preserves bytes and refuses an existing destination");
        check(!queue.saveVerifiedCopy(id, cancelled, [](qint64, qint64) { return false; }).isEmpty() &&
              !QFile::exists(cancelled), "cancelled verified copy leaves no destination");
        QFile changed(staged);
        if (!changed.open(QIODevice::WriteOnly) || changed.write("tampered resource") != 17) return 2;
        changed.close();
        check(!queue.saveVerifiedCopy(id, cancelled).isEmpty() && !QFile::exists(cancelled),
              "same-length tampering is caught before publication");
        const auto recoveryRoot = root.filePath("recovery");
        QString pending;
        {
            TransferQueue beforeRestart(recoveryRoot);
            pending = beforeRestart.addLocal(input);
        }
        TransferQueue recovered(recoveryRoot);
        check(!pending.isEmpty() && !recovered.start(pending) &&
              !recovered.start(pending, QUrl::fromLocalFile(exportPath)) &&
              recovered.start(pending, QUrl::fromLocalFile(input)),
              "restored local transfer requires an explicit matching source");
        wait.restart();
        while (recovered.activeCount() && wait.elapsed() < 2000) app.processEvents();
        check(!recovered.verifiedPath(pending).isEmpty(), "reselected transfer completes on the original record");
        const QByteArray xmppPayload(2*1024*1024,'x');
        const auto xmpp = recovered.addXmppAttachment("incoming.txt", xmppPayload);
        check(recovered.addXmppAttachment("../outside", "XMPP fixture").isEmpty() &&
              !xmpp.isEmpty() && recovered.start(xmpp), "accepted XMPP attachment enters the shared queue");
        wait.restart();
        while (recovered.activeCount() && wait.elapsed() < 2000) app.processEvents();
        QFile xmppContent(recovered.verifiedPath(xmpp));
        check(xmppContent.open(QIODevice::ReadOnly) && xmppContent.readAll() == xmppPayload,
              "received XMPP bytes use verified Downloads staging");
        return failures ? 1 : 0;
    }
    if (args.value(1) == "--mail-edit" && args.size() == 5) {
        MailEndpoint endpoint{"localhost", args.at(2).toInt(), false, "fixture", "secret"};
        const auto mode = args.at(3);
        if (mode == "intl-rename" || mode == "utf8only-rename") {
            const auto edit = modifyImapMailbox(endpoint, "Old folder", ImapMailbox::fromDisplay(QString::fromUtf8("Entwürfe")),
                                                nullptr, args.at(4).toUtf8());
            return edit.outcome == ImapEditOutcome::Accepted ? 0 : 1;
        }
        if (mode == "intl-move" || mode == "utf8only-move") {
            const auto outcome = editImapMessage(endpoint, "INBOX", "Entw&APw-rfe", 7, 42, nullptr, args.at(4).toUtf8());
            std::cout << outcome.message.toStdString() << '\n';
            return outcome.outcome == ImapEditOutcome::Accepted ? 0 : 1;
        }
        if (mode == "create-folder" || mode == "rename-folder" || mode == "reserved-folder") {
            const auto edit = modifyImapMailbox(endpoint, mode == "rename-folder" ? "Old folder" : QString{},
                mode == "reserved-folder" ? "INBOX" : "Study Notes", nullptr, args.at(4).toUtf8());
            return edit.outcome == (mode == "reserved-folder" ? ImapEditOutcome::Blocked : ImapEditOutcome::Accepted) ? 0 : 1;
        }
        const bool deleting = mode == "delete" || mode == "ambiguous";
        const auto source = deleting ? QStringLiteral("Trash") : QStringLiteral("INBOX");
        const auto destination = deleting ? QString{} : QStringLiteral("Archive");
        const auto outcome = editImapMessage(endpoint, source, destination, mode == "different-epoch" ? 6 : 7, 42,
                                             nullptr, args.at(4).toUtf8());
        std::cout << outcome.message.toStdString() << '\n';
        const auto expected = mode == "move" || mode == "delete" ? ImapEditOutcome::Accepted :
                              mode == "ambiguous" ? ImapEditOutcome::Uncertain : ImapEditOutcome::Blocked;
        return outcome.outcome == expected ? 0 : 1;
    }
    if (args.value(1) == "--mail-transport" && args.size() == 6) {
        MailEndpoint endpoint{args.at(2), args.at(3).toInt(), false, "fixture", "secret"};
        const auto ca = args.at(5).toUtf8();
        if (args.at(4) == "smtp") {
            const auto outcome = submitSmtp(endpoint, "fixture@example.invalid", {"other@example.invalid"},
                "From: fixture@example.invalid\r\nTo: other@example.invalid\r\nSubject: SMTP fixture\r\n\r\nMessage body\r\n",
                nullptr, ca);
            if (!outcome.isEmpty()) std::cerr << outcome.toStdString() << '\n';
            return outcome.isEmpty() ? 0 : 1;
        }
        if (args.at(4) == "intl-folders" || args.at(4) == "utf8-folders" || args.at(4) == "utf8-literal") {
            const auto discovered = discoverImapFolders(endpoint, nullptr, ca);
            const bool utf8 = args.at(4) == "utf8-folders";
            const QStringList expected{"INBOX", "Entw&APw-rfe",
                QString::fromLatin1(ImapMailbox::encodeUtf7(QString::fromUtf8("日本語/お知らせ"))), "Q&-A"};
            if (discovered.names != expected) std::cerr << discovered.names.join('|').toStdString() << ' ' << discovered.error.toStdString() << '\n';
            return discovered.error.isEmpty() && discovered.utf8 == utf8 && discovered.names == expected &&
                discovered.specialUse.value("drafts") == QStringList{"Entw&APw-rfe"} && discovered.unsupported == 1 ? 0 : 1;
        }
        if (args.at(4) == "intl-read" || args.at(4) == "utf8-read") {
            const auto batch = readImap(endpoint, "Entw&APw-rfe", nullptr, ca);
            if (!batch.error.isEmpty()) std::cerr << batch.error.toStdString() << '\n';
            return batch.error.isEmpty() && batch.validity == 7 && batch.messages.size() == 1 ? 0 : 1;
        }
        if (args.at(4) == "folders") {
            const auto discovered = discoverImapFolders(endpoint, nullptr, ca);
            return discovered.error.isEmpty() && discovered.names == QStringList{"INBOX","[Gmail]/Sent Mail"} &&
                discovered.specialUse.value("sent") == QStringList{"[Gmail]/Sent Mail"} ? 0 : 1;
        }
        const auto cursor = (args.at(4) == "incremental" || args.at(4) == "expunged") ? ImapCursor{7, 42} :
                            args.at(4) == "reset" ? ImapCursor{6, 50} : ImapCursor{};
        const QList<ImapFlagChange> pending = args.at(4) == "incremental" || args.at(4) == "expunged" || args.at(4) == "reset"
            ? QList<ImapFlagChange>{{42,false,true}} : QList<ImapFlagChange>{};
        if (args.at(4) == "idle" || args.at(4) == "idle-unsupported") {
            const auto idle = waitImapIdle(endpoint, "INBOX", 4000, nullptr, ca);
            if (args.at(4) == "idle-unsupported")
                return !idle.supported && idle.error.contains("does not offer IMAP IDLE") ? 0 : 1;
            if (!idle.error.isEmpty() || !idle.supported || !idle.changed)
                std::cerr << idle.error.toStdString() << " supported=" << idle.supported << " changed=" << idle.changed << '\n';
            return idle.error.isEmpty() && idle.supported && idle.changed ? 0 : 1;
        }
        const auto batch = readImap(endpoint, "INBOX", nullptr, ca, cursor, pending);
        if (!batch.error.isEmpty()) std::cerr << batch.error.toStdString() << '\n';
        if (args.at(4) == "reject") return !batch.error.isEmpty() && batch.messages.isEmpty() ? 0 : 1;
        if (args.at(4) == "invalid-inventory")
            return !batch.searched && batch.messages.isEmpty() && !batch.error.isEmpty() ? 0 : 1;
        if (args.at(4) == "expunged")
            return batch.searched && batch.inventory == QSet<quint32>{43} &&
                batch.confirmedChanges.isEmpty() && batch.messages.size() == 1 &&
                batch.messages.first().uid == 43 ? 0 : 1;
        const bool ok = batch.error.isEmpty() && batch.messages.size() == 1 &&
            batch.validity == 7 && batch.messages.first().raw.contains("IMAP fixture") &&
            batch.messages.first().uid == (args.at(4) == "incremental" ? 43U : 42U) &&
            batch.messages.first().flagged && !batch.messages.first().seen &&
            (args.at(4) != "incremental" || (batch.flagUpdates.size() == 1 && batch.flagUpdates.first().seen && batch.confirmedChanges.size() == 1));
        if (!ok) {
            std::cerr << "epoch=" << batch.validity << " msgs=" << batch.messages.size()
                      << " flags=" << batch.flagUpdates.size();
            for (const auto &update : batch.flagUpdates) std::cerr << " flag_uid=" << update.uid << " seen=" << update.seen;
            std::cerr << '\n';
        }
        return ok ? 0 : 1;
    }
    if (args.value(1) == "--pop3" && args.size() == 6) {
        const auto received = receivePop3({args.at(2), args.at(3).toInt(), args.at(4).endsWith("starttls"),
                                           "fixture", "secret"}, args.at(5).toUtf8());
        if (args.at(4).startsWith("reject"))
            return received.messages.isEmpty() && !received.error.isEmpty() ? 0 : 1;
        if (!received.error.isEmpty()) std::cerr << received.error.toStdString() << '\n';
        return received.error.isEmpty() && received.messages.size() == 1 &&
            received.messages.first().contains("Testament loopback POP3") ? 0 : 1;
    }
    if (args.size() != 6) return 2;
    QTemporaryDir profile;
    if (!profile.isValid()) return 2;
    qputenv("XDG_DATA_HOME", profile.filePath("data").toUtf8());
    qputenv("XDG_CONFIG_HOME", profile.filePath("config").toUtf8());
    app.setOrganizationName("Testament Fixtures");
    app.setApplicationName("Sprint 10");
    app.setAttribute(Qt::AA_DontUseNativeDialogs);
    int failures = 0;
    const auto check = [&failures](bool state, const char *label) {
        std::cout << (state ? "PASS " : "FAIL ") << label << '\n';
        failures += !state;
    };

    const auto mime = decodeMailText("From: fixture@example.invalid\r\n"
        "Subject: =?UTF-8?Q?Plain=20fixture?=\r\nContent-Type: multipart/alternative; boundary=one\r\n\r\n"
        "--one\r\nContent-Type: text/plain; charset=UTF-8\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n"
        "Read John=203:16\r\n--one\r\nContent-Type: text/html\r\n\r\n"
        "<img src='https://example.invalid/private'><p>HTML alternative</p>\r\n--one--\r\n");
    check(mime && mime->subject == "Plain fixture" && mime->body.contains("Read John 3:16") &&
          !mime->body.contains("HTML alternative"), "MIME multipart alternative prefers decoded plain text");
    const auto html = decodeMailText("From: fixture@example.invalid\r\nContent-Type: text/html\r\n\r\n"
        "<img src='https://example.invalid/private'><p>Read John 3:16</p>");
    check(html && html->body.contains("Read John 3:16"), "HTML-only email extracts safe display text");
    {
        NewsCache cache(profile.filePath("news.sqlite"));
        cache.setRawArticle("fixture", "header\n\narticle");
    }
    {
        NewsCache cache(profile.filePath("news.sqlite"));
        check(cache.rawArticle("fixture") == "header\n\narticle", "raw Usenet attachment article survives reopening");
    }
    const auto mailDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/mail";
    if (!QDir().mkpath(mailDirectory)) return 2;
    {
        auto database = QSqlDatabase::addDatabase("QSQLITE", "v1-fixture");
        database.setDatabaseName(mailDirectory + "/mail.sqlite");
        if (!database.open()) return 2;
        QSqlQuery query(database);
        if (!query.exec("CREATE TABLE messages(id INTEGER PRIMARY KEY,folder INTEGER NOT NULL CHECK(folder BETWEEN 0 AND 3),"
                        "sender TEXT NOT NULL,recipient TEXT NOT NULL,subject TEXT NOT NULL,body TEXT NOT NULL,"
                        "raw BLOB NOT NULL,digest BLOB UNIQUE,unread INTEGER NOT NULL)") ||
            !query.exec("INSERT INTO messages VALUES(1,2,'fixture@example.invalid','','Legacy archive','Original text',x'00',NULL,0)"))
            return 2;
    }
    QSqlDatabase::removeDatabase("v1-fixture");
    const auto latin = decodeMailText("From: fixture@example.invalid\r\nContent-Type: text/plain; charset=windows-1252\r\n"
                                     "Content-Transfer-Encoding: quoted-printable\r\n\r\nCaf=E9 =80");
    check(latin && latin->body.contains(QString::fromUtf8("Café €")), "Windows-1252 MIME text decodes");
    const QByteArray attachment = "Content-Type: multipart/related; boundary=one\n\n--one\n"
        "Content-Disposition: attachment; filename*0*=iso-8859-1''Caf%E9; filename*1*=.txt\n"
        "Content-Transfer-Encoding: base64\n\nYWJj\n--one--\n";
    const auto decodedAttachment = decodeNewsAttachment(attachment);
    check(decodedAttachment.filename == QString::fromUtf8("Café.txt") && decodedAttachment.bytes == "abc" &&
          !decodeNewsAttachment(QByteArray(attachment).replace("Caf%E9", "%2Fetc")).isValid(),
          "international MIME attachment names decode and encoded paths are refused");
    const auto emlPath = profile.filePath("fixture.eml");
    QFile eml(emlPath);
    const QByteArray raw = "From: fixture@example.invalid\r\nTo: reader@example.invalid\r\n"
                           "Subject: Offline mail fixture\r\n\r\nRead John 3:16\r\n";
    if (!eml.open(QIODevice::WriteOnly) || eml.write(raw) != raw.size()) return 2;
    eml.close();
    {
        ModuleStore personal(profile.filePath("modules"));
        check(personal.importPersonalText(emlPath, "Private reading note") &&
              !personal.importPersonalText(emlPath, "Duplicate content"), "personal plain-text imports are deduplicated");
        const auto installed = personal.installed();
        check(installed.size() == 1 && personal.readText(installed.first()).contains("Read John 3:16") &&
              !personal.exportPack(installed.first(), profile.filePath("private.tpack")),
              "personal text stays readable and excluded from redistribution");
    }
    {
        MailWorkspace mail(nullptr);
        mail.show();
        auto *import = named<QPushButton>(mail, "Import EML…");
        auto *folders = namedList(mail, "Local mail folders");
        auto *initialMessages = namedList(mail, "Messages");
        if (!folders || !initialMessages) return 2;
        folders->setCurrentRow(2);
        check(initialMessages->count() == 1 && initialMessages->item(0)->text() == "Legacy archive",
              "Sprint 10 mail profile migrates with its original archive row");
        folders->setCurrentRow(0);
        auto *compose = named<QPushButton>(mail, "New draft…");
        if (!import || !compose) return 2;
        chooseFile(emlPath);
        import->click();
        chooseFile(emlPath);
        import->click();
        auto *messages = namedList(mail, "Messages");
        auto *reader = mail.findChild<QPlainTextEdit *>();
        if (!messages || !reader) return 2;
        messages->setCurrentRow(0);
        check(messages->count() == 1 && reader->toPlainText().contains("Read John 3:16"),
              "EML import, exact duplicate refusal and plain-text reader");
        QTimer::singleShot(0, &mail, [] {
            if (auto *dialog = QApplication::activeModalWidget()) {
                const auto fields = dialog->findChildren<QLineEdit *>();
                fields.value(1)->setText("fixture@example.invalid");
                fields.value(2)->setText("Persisted draft");
                dialog->findChild<QPlainTextEdit *>()->setPlainText("Draft body");
                dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
            }
        });
        compose->click();
        check(reader->toPlainText().contains("Draft body"), "local draft save");
    }
    {
        MailWorkspace reopened(nullptr);
        auto *folders = namedList(reopened, "Local mail folders");
        auto *messages = namedList(reopened, "Messages");
        if (!folders || !messages) return 2;
        folders->setCurrentRow(1);
        messages->setCurrentRow(0);
        check(messages->count() == 1 &&
              reopened.findChild<QPlainTextEdit *>()->toPlainText().contains("Persisted draft"),
              "draft recovered from local SQLite when workspace reopens");
    }

    QWidget owner;
    int scriptureRefreshes = 0;
    const auto manage = [&](int row, const QString &path, bool remove = false) {
        QTimer::singleShot(0, &owner, [&owner, row, path, remove] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            dialog->findChild<QListWidget *>()->setCurrentRow(row);
            if (remove) {
                QTimer::singleShot(0, &owner, [] {
                    if (auto *confirmation = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                        confirmation->button(QMessageBox::Yes)->click();
                });
                named<QPushButton>(*dialog, "Remove…")->click();
            } else {
                chooseFile(path);
                named<QPushButton>(*dialog, "Install from file…")->click();
            }
            dialog->reject();
        });
        manageReviewedCollections(&owner, [](const QString &) {}, [&] { ++scriptureRefreshes; });
    };
    const QStringList packages{args.at(2), args.at(3), args.at(4), args.at(4), args.at(5)};
    for (int row = 0; row < packages.size(); ++row) manage(row, packages.at(row));
    check(scriptureRefreshes == 2, "scripture installation requests a live refresh");
    check(!managedCollectionPath("smith").isEmpty() && !managedCollectionPath("wesley").isEmpty() &&
          !managedCollectionPath("step-greek").isEmpty(), "research collection packages installed");
    manage(2, {}, true);
    check(managedCollectionPath("smith").isEmpty() && !managedCollectionPath("wesley").isEmpty(),
          "Smith removal preserves independently installed Wesley");
    QString error;
    auto snapshot = managedScriptureDatabase(args.at(1), error);
    ScriptureEngine scripture;
    check(!snapshot.isEmpty() && scripture.open(snapshot) &&
          !scripture.search({"John 3:16","enggnv",{}, {}}).hits.isEmpty() &&
          !scripture.search({"John 3:16","engwebpb",{}, {}}).hits.isEmpty(),
          "both individually installed Scripture editions search offline");
    if (!error.isEmpty()) std::cout << error.toStdString() << '\n';
    manage(0, {}, true);
    snapshot = managedScriptureDatabase(args.at(1), error);
    check(!snapshot.isEmpty() && scripture.open(snapshot) &&
          scripture.search({"John 3:16","enggnv",{}, {}}).hits.isEmpty() &&
          !scripture.search({"John 3:16","engwebpb",{}, {}}).hits.isEmpty(),
          "Geneva removal preserves WEB British");

    {
        IrcHistory history;
        check(history.open(), "IRC history database opens");
        history.append("network-a", "#fixture", "a local chat line");
    }
    {
        IrcHistory history;
        const auto rows = history.recent("network-a");
        check(rows.size() == 1 && rows.first().second == "a local chat line" &&
            history.recent("network-b").isEmpty(), "IRC history reopens and isolates network identities");
    }

    FellowshipWorkspace fellowship(scripture, nullptr);
    auto *add = named<QToolButton>(fellowship, "New IRC connection");
    if (!add) return 2;
    add->click();
    QTabWidget *sessions = nullptr;
    for (auto *tabs : fellowship.findChildren<QTabWidget *>())
        if (tabs->accessibleName() == "IRC connections") sessions = tabs;
    check(sessions && sessions->count() == 2 &&
          sessions->widget(0)->findChild<QLineEdit *>() != sessions->widget(1)->findChild<QLineEdit *>(),
          "IRC connection tabs have independent controls");
    FellowshipWorkspace reopenedFellowship(scripture, nullptr);
    QTabWidget *restoredSessions = nullptr;
    for (auto *tabs : reopenedFellowship.findChildren<QTabWidget *>())
        if (tabs->accessibleName() == "IRC connections") restoredSessions = tabs;
    check(restoredSessions && restoredSessions->count() == 2,
          "IRC connection tabs restore offline in a new workspace");
    return failures ? 1 : 0;
}
