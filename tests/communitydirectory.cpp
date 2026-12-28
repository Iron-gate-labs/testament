#include <iostream>
#include "communitydirectory.h"
#include "endpointdirectory.h"
#include <QApplication>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir profile;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,profile.path());
    app.setOrganizationName("Testament test");
    app.setApplicationName("Community directory");
    QWidget window;
    int checks = 0;
    // Telnet boards in the bundled directory before one is removed below (12B added Christian boards).
    const int bundledTelnet = communityEntries("Telnet").size();
    if (bundledTelnet < 2) { std::cerr << "bundled Telnet entries " << bundledTelnet << std::endl; return 10; }
    for (int opening=0; opening<2; ++opening) {
        QTimer::singleShot(0,&window,[&] {
            auto *dialog = qobject_cast<QDialog *>(app.activeModalWidget());
            if (!dialog) {
                if (auto *modal=app.activeModalWidget()) modal->close();
                return;
            }
            auto *rows = dialog->findChild<QListWidget *>();
            auto *search = dialog->findChild<QLineEdit *>();
            auto *details = dialog->findChild<QPlainTextEdit *>();
            if (rows && search && details) {
                std::cerr << "opening " << opening << " rows " << rows->count() << std::endl;
                if (opening == 0 && rows->count() >= 35) ++checks;
                search->setText("telnetbible.com");
                std::cerr << "after search rows " << rows->count() << " details " << details->toPlainText().toStdString() << std::endl;
                if (opening == 0 && rows->count() == 1 && details->toPlainText().contains("Unencrypted")) {
                    ++checks;
                    for (auto *action : dialog->findChildren<QPushButton *>())
                        if (action->text() == "Remove") action->click();
                }
                if (opening == 1 && !rows->count()) ++checks;
            }
            dialog->reject();
        });
        showCommunityDirectory(&window);
    }
    if (checks!=3 || communityEntries("Telnet").size()!=bundledTelnet-1) { std::cerr << "directory checks " << checks << " of 3, Telnet entries " << communityEntries("Telnet").size() << std::endl; return 1; }
    const auto exported=exportCommunityDirectory();
    auto envelope=QJsonDocument::fromJson(exported).object();
    if (envelope.value("suppressed").toArray().size()!=1 || exported.contains("\"notes\"")) return 2;
    auto entries=envelope.value("entries").toArray();
    entries.append(QJsonObject{{"id","test-local"},{"name","Local test"},{"protocol","Telnet"},
                               {"host","127.0.0.1"},{"port",2323},{"favorite",true}});
    for (int i=0;i<entries.size();++i) {
        auto row=entries.at(i).toObject();
        if (row.value("id")=="irc-rizon") {
            row.insert("disabled",true);
            entries[i]=row;
            break;
        }
    }
    envelope.insert("entries",entries);
    const auto imported=QJsonDocument(envelope).toJson();
    app.setApplicationName("Directory round trip");
    if (!importCommunityDirectory(imported)) return 3;
    EndpointDirectory irc("test/irc",true,&window);
    EndpointDirectory boards("test/boards",false,&window);
    if (irc.selector()->currentIndex()!=-1 || boards.selector()->currentIndex()!=-1 ||
        irc.selector()->findData("irc-libera-chat")<0 || irc.selector()->findData("irc-rizon")>=0 ||
        boards.selector()->findData("bible-bbs")>=0 || boards.selector()->itemData(0)!="test-local")
        return 4;
    boards.selector()->setCurrentIndex(0);
    if (boards.selected().host!="127.0.0.1" || boards.selected().tls) return 5;
    const auto stable=exportCommunityDirectory();
    if (!importCommunityDirectory(imported) || exportCommunityDirectory()!=stable ||
        importCommunityDirectory(QByteArray(1024*1024+1,'x'))) return 6;
    entries.append(QJsonObject{{"id","bad"},{"name","bad"},{"protocol","Telnet"},
                               {"host","127.0.0.1"},{"port",23},{"password","private"}});
    envelope.insert("entries",entries);
    if (importCommunityDirectory(QJsonDocument(envelope).toJson()) || exportCommunityDirectory()!=stable) return 7;
    // --- Sprint 12B: provenance schema, held entries, preferences survive catalogue updates ---------
    const QJsonObject held{{"id","held-example"},{"name","Held example"},{"protocol","IRC"},{"host","irc.example.net"},
                           {"port",6697},{"status","Held pending investigation"}};
    if (communityEntryConnectable(held)) return 20;
    // Entries on hold must not ship in the bundled directory.
    for (const auto &protocol : {"IRC","XMPP","Usenet","Telnet"})
        for (const auto &value : communityEntries(protocol))
            if (value.toObject().value("status") == "Held pending investigation") return 26;
    const auto libera = communityEntry("irc-libera-chat");
    if (!communityEntryConnectable(libera) || libera.value("alternates").toArray().isEmpty() ||
        libera.value("website").toString() != "https://libera.chat/" || libera.value("verification").toArray().isEmpty())
        return 21;
    int christian = 0, ircNetworks = 0;
    for (const auto &protocol : {"IRC","XMPP","Usenet","Telnet"})
        for (const auto &value : communityEntries(protocol)) {
            const auto row = value.toObject();
            christian += row.value("christian").toBool();
            if (QString(protocol) == "IRC" && !row.value("host").toString().isEmpty()) ++ircNetworks;
            if (!row.value("edited").toBool() && (row.value("category").toString().isEmpty() || row.value("method").toString().isEmpty())) {
                std::cerr << "missing provenance " << row.value("id").toString().toStdString() << std::endl; return 22;
            }
        }
    if (christian < 8 || ircNetworks < 12) { std::cerr << christian << " christian, " << ircNetworks << " IRC" << std::endl; return 23; }
    // A pre-12B profile stored a whole copy of a built-in entry to remember a favourite. The copy is
    // stale (old port, old status) but must not hide the updated bundled entry.
    app.setApplicationName("Legacy preference migration");
    {
        QSettings settings;
        QJsonObject staleCopy{{"id","irc-oftc"},{"name","OFTC"},{"protocol","IRC"},{"host","irc.oftc.net"},{"port",6667},
                              {"status","Officially documented"},{"favorite",true}};
        QJsonObject ownEntry{{"id","3b4a2f8e-0000-4000-8000-000000000001"},{"name","My church server"},{"protocol","IRC"},
                             {"host","irc.example.org"},{"port",6697},{"status","Unverified candidate"}};
        QJsonObject orphan{{"id","irc-withdrawn"},{"name","Withdrawn network"},{"protocol","IRC"},
                           {"host","irc.example.net"},{"port",6697},{"target","#withdrawn"},{"status","Officially documented"},{"favorite",true}};
        settings.setValue("communityDirectory/entries", QJsonDocument(QJsonObject{{"version",1},
            {"entries",QJsonArray{staleCopy,ownEntry,orphan}}}).toJson());
    }
    const auto oftc = communityEntry("irc-oftc");
    if (oftc.value("port").toInt() != 6697 || !oftc.value("favorite").toBool() ||
        communityEntry("3b4a2f8e-0000-4000-8000-000000000001").value("host") != "irc.example.org" ||
        !communityEntry("irc-withdrawn").isEmpty())
        return 24;
    const auto favourites = communityEntries("IRC");
    if (favourites.isEmpty() || favourites.first().toObject().value("id") != "irc-oftc") return 25;
    return 0;
}
