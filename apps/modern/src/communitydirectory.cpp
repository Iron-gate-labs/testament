#include "runtimepaths.h"
#include "communitydirectory.h"
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QSplitter>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace {
using Entries = QMap<QString, QJsonObject>;
const QStringList protocols{"IRC","Usenet","RSS","Atom","Podcast","Telnet","SSH","FTP","FTPS","SFTP","Website","Catalog","XMPP"};
const QStringList fields{"id","name","protocol","host","target","status","source","notes","language","review",
                         "category","website","security","authentication","access","method","limitations"};
const QStringList listFields{"channels","alternates","verification"};
const QStringList flagFields{"favorite","disabled","christian","edited"};
const QStringList verificationTerms{"Officially documented","Transport verified","Protocol registration verified",
    "Community existence verified","Authentication required","Unavailable or historical","Held pending investigation",
    "Unverified candidate","No externally verified service","Historically listed"};
const QHash<QString,QString> fieldLabels{{"name","Name"},{"protocol","Protocol"},{"category","Category"},{"host","Host"},
    {"target","Destination"},{"status","Status"},{"verification","Verification"},{"method","Verification method"},
    {"review","Verified on"},{"security","Configured transport"},{"authentication","Authentication"},{"access","Access"},
    {"channels","Known Christian channels, rooms or groups"},{"alternates","Alternate endpoints"},{"website","Official website"},
    {"source","Provenance"},{"limitations","Known limitations"},{"notes","Notes"},{"language","Language"}};

// Describes what Testament itself enforces. A conventional port number is never presented as
// proof of encryption: TLS is confirmed only by a successful, verified connection.
QString communityTransportSecurity(const QJsonObject &entry) {
    const auto protocol = entry.value("protocol").toString();
    const int port = entry.value("port").toInt();
    if (protocol == "Telnet")
        return "Unencrypted. Telnet has no encryption; everything typed, including any password, crosses the network in cleartext.";
    if (protocol == "XMPP") return "Testament requires TLS for XMPP and refuses unverified certificates.";
    if (protocol == "IRC") {
        const auto configured = entry.value("security").toString();
        QString text = configured == "Plaintext"
            ? QString("Configured without TLS because the network documents no TLS port. Testament asks before every unencrypted connection and never sends passwords over it.")
            : configured == "TLS" ? QString("Configured for TLS. Testament verifies the certificate and hostname and never falls back to an unencrypted connection.")
            : QString("Testament uses TLS only when the saved connection enables it, verifies the certificate, and asks before connecting without TLS.");
        if (port == 6697 || port == 7000 || port == 9999) text += QString(" Port %1 is commonly used for TLS; this is not confirmed until you connect.").arg(port);
        if (port == 6667) text += " Port 6667 is commonly used without encryption.";
        return text;
    }
    if (protocol == "Usenet") {
        QString text = "Encryption depends on the saved connection's TLS setting and is confirmed only when connecting.";
        if (port == 563) text += " Port 563 is commonly used for TLS.";
        if (port == 119) text += " Port 119 is commonly used without encryption.";
        return text;
    }
    return {};
}
constexpr int fileLimit = 1024 * 1024;

bool valid(const QJsonObject &entry)
{
    const QRegularExpression id("^[a-z0-9][a-z0-9-]{0,63}\\z");
    const QRegularExpression hostname("^[A-Za-z0-9](?:[A-Za-z0-9.-]{0,251}[A-Za-z0-9])?\\z");
    static const QRegularExpression control("[\\x00-\\x1f\\x7f]");
    for (const auto &key : entry.keys()) {
        const auto value = entry.value(key);
        if (key == "port") continue;
        if (flagFields.contains(key)) { if (!value.isBool()) return false; continue; }
        if (listFields.contains(key)) {
            const auto items = value.toArray();
            if (!value.isArray() || items.size() > 40) return false;
            for (const auto &item : items)
                if (!item.isString() || item.toString().isEmpty() || item.toString().size() > 200 ||
                    item.toString().contains(control) ||
                    (key == "verification" && !verificationTerms.contains(item.toString())))
                    return false;
            continue;
        }
        if (!fields.contains(key) || !value.isString() || value.toString().size() > 1024 ||
            value.toString().contains(control))
            return false;
    }
    const auto httpsOrEmpty = [](const QString &text) {
        const QUrl url(text, QUrl::StrictMode);
        return text.isEmpty() || (url.isValid() && url.scheme() == "https" && !url.host().isEmpty() &&
                                  url.userInfo().isEmpty() && !url.hasFragment());
    };
    if (!httpsOrEmpty(entry.value("website").toString())) return false;
    const auto host = entry.value("host").toString();
    const auto port = entry.value("port").toInt(-1);
    const auto target = entry.value("target").toString();
    const bool safeTarget = !target.contains("://") && !target.contains('@') &&
                            (!target.contains('?') || (host == "www.biblegateway.com" &&
                              target == "/votd/get/?format=atom"));
    return id.match(entry.value("id").toString()).hasMatch() &&
           !entry.value("name").toString().trimmed().isEmpty() &&
           protocols.contains(entry.value("protocol").toString()) &&
           (host.isEmpty() || hostname.match(host).hasMatch()) && port >= 0 && port <= 65535 &&
           (!host.isEmpty() || port == 0) && safeTarget &&
           httpsOrEmpty(entry.value("source").toString());
}

bool readEntries(const QByteArray &data, Entries &out)
{
    if (data.size() > fileLimit)
        return false;
    const auto obj = QJsonDocument::fromJson(data).object();
    const auto rows = obj.value("entries");
    if (obj.value("version").toInt() != 1 || !rows.isArray() || rows.toArray().size() > 500)
        return false;
    Entries result;
    for (const auto &value : rows.toArray()) {
        auto entry = value.toObject();
        const auto id = entry.value("id").toString();
        if (!valid(entry) || result.contains(id))
            return false;
        result.insert(id, entry);
    }
    out = result;
    return true;
}

QByteArray serialize(const Entries &entries)
{
    QJsonArray rows;
    for (const auto &entry : entries)
        rows.append(entry);
    return QJsonDocument(QJsonObject{{"version",1},{"entries",rows}}).toJson();
}

bool loadDirectory(Entries &defaults, Entries &overrides, QStringList &suppressed)
{
    QFile catalog(runtimeResourceRoot() + "/resources/directory/christian.json");
    QSettings settings;
    const auto stored=settings.value("communityDirectory/entries").toByteArray();
    suppressed=settings.value("communityDirectory/removed").toStringList();
    return catalog.open(QIODevice::ReadOnly) && readEntries(catalog.read(fileLimit+1),defaults) &&
           (stored.isEmpty() || readEntries(stored,overrides));
}

QJsonObject withoutPreferences(QJsonObject entry)
{
    for (const auto &key : {"notes","favorite","disabled","edited"}) entry.remove(key);
    return entry;
}

// A profile override is either the user's own edit (kept as written) or a preference such as a
// favourite or a disabled flag on a built-in entry. Preferences are applied on top of the current
// bundled entry, so catalogue updates still reach favourited networks. Profiles from before 12B
// stored a full copy for every preference; such copies are recognised and treated the same way.
bool userEdited(const QJsonObject &entry, const Entries &defaults, const QString &id)
{
    if (entry.contains("edited")) return entry.value("edited").toBool();
    if (!defaults.contains(id)) return entry.value("status").toString() == "Unverified candidate";
    return withoutPreferences(entry) != withoutPreferences(defaults.value(id)) &&
           entry.value("status").toString() == "Unverified candidate";
}

Entries mergedEntries(const Entries &defaults, const Entries &overrides, const QStringList &suppressed)
{
    Entries result = defaults;
    for (auto it=overrides.cbegin(); it!=overrides.cend(); ++it) {
        if (userEdited(it.value(), defaults, it.key())) { result.insert(it.key(), it.value()); continue; }
        if (!defaults.contains(it.key())) continue;   // preference for a built-in entry that no longer exists
        auto entry = defaults.value(it.key());
        for (const auto &flag : {"favorite","disabled"})
            if (it.value().contains(flag)) entry.insert(flag, it.value().value(flag));
        result.insert(it.key(), entry);
    }
    for (const auto &id : suppressed) result.remove(id);
    return result;
}

void storeDirectory(const Entries &overrides,const QStringList &suppressed)
{
    QSettings settings;
    settings.setValue("communityDirectory/entries",serialize(overrides));
    settings.setValue("communityDirectory/removed",suppressed);
    settings.sync();
}

}

QString communityConnectability(const QJsonObject &entry)
{
    const auto status = entry.value("status").toString();
    const auto protocol = entry.value("protocol").toString();
    if (entry.value("disabled").toBool()) return "Disabled in this profile.";
    if (status == "Held pending investigation") return "Held pending investigation; not connectable.";
    if (status == "Unavailable or historical" || status == "No externally verified service")
        return "No current endpoint to connect to.";
    if (entry.value("host").toString().isEmpty() || entry.value("port").toInt() <= 0)
        return "No documented endpoint and port.";
    const bool interactiveBoard = protocol == "Telnet" || protocol == "SSH" || protocol == "SFTP";
    if (status == "Unverified candidate" && !interactiveBoard)
        return "Unverified lead; add it as your own entry to connect.";
    return {};
}

bool communityEntryConnectable(const QJsonObject &entry)
{
    return communityConnectability(entry).isEmpty();
}

QString communityStatusLabel(const QString &status)
{
    static const QHash<QString,QString> labels{{"Officially documented","documented, not yet tested"},
        {"Transport verified","transport verified"},{"Protocol registration verified","registration verified"},
        {"Community existence verified","community verified"},{"Unverified candidate","unverified"},
        {"Unavailable or historical","historical"},{"Held pending investigation","held"},
        {"No externally verified service","no verified service"},{"Historically listed","historical"}};
    return labels.value(status, status.toLower());
}

QJsonObject communityEntry(const QString &id)
{
    Entries defaults, overrides;
    QStringList suppressed;
    if (!loadDirectory(defaults,overrides,suppressed)) return {};
    return mergedEntries(defaults, overrides, suppressed).value(id);
}

QByteArray exportCommunityDirectory()
{
    Entries defaults, overrides;
    QStringList suppressed;
    if (!loadDirectory(defaults,overrides,suppressed)) return {};
    defaults = mergedEntries(defaults, overrides, suppressed);
    for (auto &entry : defaults) entry.remove("notes");
    QJsonArray removed;
    for (const auto &id : suppressed) removed.append(id);
    auto envelope=QJsonDocument::fromJson(serialize(defaults)).object();
    envelope.insert("suppressed",removed);
    return QJsonDocument(envelope).toJson();
}

bool importCommunityDirectory(const QByteArray &data)
{
    Entries incoming,defaults,overrides;
    QStringList suppressed;
    if (!readEntries(data,incoming) || !loadDirectory(defaults,overrides,suppressed)) return false;
    const auto removals=QJsonDocument::fromJson(data).object().value("suppressed");
    if (!removals.isUndefined() && (!removals.isArray() || removals.toArray().size()>500)) return false;
    for (const auto &value : removals.toArray()) {
        const auto id=value.toString();
        if (!value.isString() || !defaults.contains(id) || incoming.contains(id)) return false;
        if (!overrides.contains(id) && !suppressed.contains(id)) suppressed.append(id);
    }
    for (auto it=incoming.cbegin(); it!=incoming.cend(); ++it) {
        if (overrides.contains(it.key()) || suppressed.contains(it.key())) continue;
        auto entry=it.value();
        entry.remove("notes");
        auto original=defaults.value(it.key());
        auto candidate=entry;
        for (const auto &key : {"notes","favorite","disabled"}) {
            original.remove(key);
            candidate.remove(key);
        }
        if (candidate==original) {
            if (!entry.value("favorite").toBool() && !entry.value("disabled").toBool()) continue;
            entry=defaults.value(it.key());
            entry.insert("favorite",it.value().value("favorite").toBool());
            entry.insert("disabled",it.value().value("disabled").toBool());
        } else {
            // Imported changes are the importer's own data: never shown as bundled or verified.
            const auto status = entry.value("status").toString();
            if (status.isEmpty() || (status!="Held pending investigation" && status!="Unavailable or historical"))
                entry.insert("status","Unverified candidate");
            entry.insert("edited",true);
            entry.remove("verification");
        }
        overrides.insert(it.key(),entry);
    }
    if (overrides.size()>450 || serialize(overrides).size()>fileLimit) return false;
    storeDirectory(overrides,suppressed);
    return true;
}

QJsonArray communityEntries(const QString &protocol)
{
    Entries entries, overrides;
    QStringList suppressed;
    if (!loadDirectory(entries,overrides,suppressed)) return {};
    entries = mergedEntries(entries, overrides, suppressed);
    QJsonArray result;
    for (bool favorites : {true,false})
        for (const auto &entry : entries)
            if (entry.value("protocol")==protocol && !entry.value("disabled").toBool() &&
                entry.value("favorite").toBool()==favorites)
                result.append(entry);
    return result;
}

void showCommunityDirectory(QWidget *parent)
{
    Entries defaults, overrides;
    QStringList suppressed;
    if (!loadDirectory(defaults,overrides,suppressed)) {
        QMessageBox::warning(parent,"Christian directory","The built-in or profile directory could not be read.");
        return;
    }
    const auto save=[&] { storeDirectory(overrides,suppressed); };
    QDialog dialog(parent);
    dialog.setWindowTitle("Christian community and resource directory");
    dialog.resize(690,445);
    auto *layout = new QVBoxLayout(&dialog);
    auto *search = new QLineEdit;
    search->setPlaceholderText("Search names, destinations, language or status");
    layout->addWidget(search);
    auto *filters = new QHBoxLayout;
    auto *filter = new QComboBox;
    filter->setAccessibleName("Directory protocol filter");
    filter->addItem("All protocols");
    filter->addItems(protocols);
    filters->addWidget(filter, 1);
    auto *statusFilter = new QComboBox;
    statusFilter->setAccessibleName("Directory status filter");
    statusFilter->addItems({"Any status","Connectable now","Officially documented","Transport verified",
                            "Protocol registration verified","Community existence verified","Unverified candidate",
                            "Unavailable or historical","Held pending investigation"});
    filters->addWidget(statusFilter, 1);
    auto *christianOnly = new QCheckBox("Christian communities");
    christianOnly->setAccessibleName("Show only Christian communities");
    filters->addWidget(christianOnly);
    auto *favoritesOnly = new QCheckBox("Favorites");
    favoritesOnly->setAccessibleName("Show only favorites");
    filters->addWidget(favoritesOnly);
    layout->addLayout(filters);
    auto *panes = new QSplitter;
    auto *list = new QListWidget;
    auto *detail = new QPlainTextEdit;
    detail->setReadOnly(true);
    panes->addWidget(list);
    panes->addWidget(detail);
    layout->addWidget(panes);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    auto *actionGrid = new QGridLayout;
    layout->insertLayout(layout->count()-1,actionGrid);
    int actionIndex = 0;
    Entries visible;
    const auto selected = [&] { return list->currentItem() ? list->currentItem()->data(Qt::UserRole).toString() : QString{}; };
    const auto render = [&] {
        const auto id = selected();
        visible = mergedEntries(defaults, overrides, suppressed);
        list->clear();
        for (auto it=visible.cbegin(); it!=visible.cend(); ++it) {
            const auto &entry = it.value();
            const auto protocol = entry.value("protocol").toString();
            if (filter->currentIndex() && protocol != filter->currentText())
                continue;
            if (christianOnly->isChecked() && !entry.value("christian").toBool())
                continue;
            if (favoritesOnly->isChecked() && !entry.value("favorite").toBool())
                continue;
            if (statusFilter->currentIndex() == 1 && !communityEntryConnectable(entry))
                continue;
            if (statusFilter->currentIndex() > 1 && entry.value("status").toString() != statusFilter->currentText() &&
                !entry.value("verification").toArray().contains(statusFilter->currentText()))
                continue;
            if (!QString::fromUtf8(QJsonDocument(entry).toJson(QJsonDocument::Compact)).contains(search->text(),Qt::CaseInsensitive))
                continue;
            auto *item = new QListWidgetItem(entry.value("name").toString() + " · " + protocol + " · " +
                communityStatusLabel(entry.value("status").toString()) +
                (entry.value("favorite").toBool() ? " ★" : "") +
                (entry.value("disabled").toBool() ? " (disabled)" : ""),list);
            item->setData(Qt::UserRole,it.key());
            if (it.key()==id)
                list->setCurrentItem(item);
        }
        if (list->currentRow()<0 && list->count())
            list->setCurrentRow(0);
    };
    QObject::connect(list,&QListWidget::currentItemChanged,&dialog,[&] {
        const auto entry = visible.value(selected());
        QStringList lines;
        if (entry.isEmpty()) { detail->clear(); return; }
        for (const auto &field : {"name","protocol","category","host","target","status","verification","review",
                                  "method","security","authentication","access","channels","alternates","website",
                                  "source","limitations","notes","language"}) {
            const auto value = entry.value(field);
            const auto text = value.isArray() ? [&] { QStringList items; for (const auto &item : value.toArray()) items << item.toString(); return items.join(", "); }()
                                              : value.toString();
            if (text.isEmpty()) continue;
            lines << fieldLabels.value(field).toUpper() + "\n" + text;
            if (QString(field) == "host" && entry.value("port").toInt())
                lines << "PORT\n" + QString::number(entry.value("port").toInt());
        }
        const auto security = communityTransportSecurity(entry);
        if (!security.isEmpty()) lines.insert(qMin(2, int(lines.size())), "SECURITY\n" + security);
        const auto blocked = communityConnectability(entry);
        lines.insert(qMin(3, int(lines.size())), "IN TESTAMENT\n" + (blocked.isEmpty()
            ? QString("Can be selected in its workspace. Testament never connects until you choose Connect.")
            : blocked));
        if (entry.value("edited").toBool()) lines << "ENTRY\nYour own entry or edit; kept across directory updates.";
        detail->setPlainText(lines.join("\n\n"));
    });
    QObject::connect(search,&QLineEdit::textChanged,&dialog,render);
    QObject::connect(filter,&QComboBox::currentIndexChanged,&dialog,render);
    QObject::connect(statusFilter,&QComboBox::currentIndexChanged,&dialog,render);
    QObject::connect(christianOnly,&QCheckBox::toggled,&dialog,render);
    QObject::connect(favoritesOnly,&QCheckBox::toggled,&dialog,render);
    const auto action = [&](const QString &label, auto callback) {
        auto *button = new QPushButton(label);
        actionGrid->addWidget(button,actionIndex/4,actionIndex%4);
        ++actionIndex;
        QObject::connect(button,&QPushButton::clicked,&dialog,callback);
    };
    const auto edit = [&](bool adding) {
        const auto id = adding ? QUuid::createUuid().toString(QUuid::WithoutBraces) : selected();
        if (id.isEmpty() || (adding && overrides.size()>=450))
            return;
        auto entry = visible.value(id);
        QDialog editor(&dialog);
        editor.setWindowTitle(adding ? "Add destination" : "Edit destination");
        auto *form = new QFormLayout(&editor);
        auto *kind = new QComboBox;
        kind->addItems(protocols);
        kind->setCurrentText(entry.value("protocol").toString());
        form->addRow("Protocol",kind);
        QMap<QString,QLineEdit*> inputs;
        for (const auto &field : {"name","host","port","target","language","notes"}) {
            auto *input = new QLineEdit;
            input->setMaxLength(1024);
            input->setText(QString(field)=="port" ? QString::number(entry.value("port").toInt()) : entry.value(field).toString());
            inputs.insert(field,input);
            form->addRow(QString(field),input);
        }
        auto *confirm = new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
        form->addRow(confirm);
        QObject::connect(confirm,&QDialogButtonBox::rejected,&editor,&QDialog::reject);
        QObject::connect(confirm,&QDialogButtonBox::accepted,&editor,[&] {
            for (auto it=inputs.cbegin(); it!=inputs.cend(); ++it)
                entry.insert(it.key(),it.value()->text().trimmed());
            bool ok = false;
            const int port = inputs.value("port")->text().toInt(&ok);
            entry.insert("id",id);
            entry.insert("port",ok ? port : -1);
            entry.insert("protocol",kind->currentText());
            entry.insert("status","Unverified candidate");
            entry.insert("edited",true);
            entry.remove("review");
            entry.remove("verification");
            entry.remove("method");
            if (!valid(entry)) {
                QMessageBox::warning(&editor,"Directory","Enter a name, a valid hostname and a port from 0 to 65535. Use 0 when the port is unknown.");
                return;
            }
            overrides.insert(id,entry);
            save();
            editor.accept();
        });
        if (editor.exec()==QDialog::Accepted)
            render();
    };
    action("Add",[&]{ edit(true); });
    action("Edit",[&]{ edit(false); });
    const auto toggle = [&](const QString &field) {
        const auto id=selected();
        if (id.isEmpty()) return;
        auto entry=visible.value(id);
        entry.insert(field,!entry.value(field).toBool());
        overrides.insert(id,entry);
        save(); render();
    };
    action("Favorite",[&]{ toggle("favorite"); });
    action("Enable / Disable",[&]{ toggle("disabled"); });
    action("Remove",[&] {
        const auto id=selected();
        if (id.isEmpty()) return;
        if (defaults.contains(id) && !suppressed.contains(id)) suppressed.append(id);
        overrides.remove(id);
        save(); render();
    });
    action("Restore entry",[&] {
        QStringList candidates = suppressed;
        for (const auto &id : defaults.keys())
            if (overrides.contains(id) && !candidates.contains(id)) candidates.append(id);
        if (candidates.isEmpty()) return;
        bool ok = false;
        const auto id = QInputDialog::getItem(&dialog,"Restore built-in entry","Built-in entry",
                                              candidates,0,false,&ok);
        if (!ok) return;
        overrides.remove(id);
        suppressed.removeAll(id);
        save(); render();
    });
    action("Restore defaults",[&] {
        if (QMessageBox::question(&dialog,"Restore defaults","Restore built-in destinations and their original settings? Custom entries will be kept.",
                                  QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
        for (const auto &id : defaults.keys()) overrides.remove(id);
        suppressed.clear();
        save(); render();
    });
    action("Import",[&] {
        QFile file(QFileDialog::getOpenFileName(&dialog,"Import directory",{}, "Directory JSON (*.json)"));
        if (file.fileName().isEmpty()) return;
        if (!file.open(QIODevice::ReadOnly) || !importCommunityDirectory(file.read(fileLimit+1)) ||
            !loadDirectory(defaults,overrides,suppressed)) {
            QMessageBox::warning(&dialog,"Directory","The directory file is invalid or exceeds the entry limit.");
            return;
        }
        render();
    });
    action("Export",[&] {
        const auto path=QFileDialog::getSaveFileName(&dialog,"Export directory", "christian-directory.json","Directory JSON (*.json)");
        if (path.isEmpty()) return;
        const auto data=exportCommunityDirectory();
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data)!=data.size() || !file.commit())
            QMessageBox::warning(&dialog,"Directory","Could not write directory export.");
    });
    render();
    dialog.exec();
}
