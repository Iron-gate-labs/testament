#include "feedreader.h"
#include "feedworkspace.h"
#include <QApplication>
#include <QEventLoop>
#include <QLineEdit>
#include <QHostAddress>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>

int main(int argc, char **argv) {
    QApplication app(argc,argv);
    QTemporaryDir profile;
    if (!profile.isValid() || argc < 2) return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,profile.path());
    app.setOrganizationName("Testament Tests");
    app.setApplicationName("Feeds");
    int failures = 0;
    const auto check = [&](bool ok, const char *label) {
        std::cout << (ok ? "PASS " : "FAIL ") << label << '\n';
        failures += !ok;
    };
    const QByteArray rss = R"(<rss version="2.0"><channel><item><title>New episode</title>
      <guid>id-one</guid><author>Reader</author><pubDate>Sat, 28 Nov 2026 12:00:00 GMT</pubDate>
      <link>/episode</link><description><![CDATA[<b>John 3:16</b><img src="https://invalid.example/track.png">]]></description>
      <enclosure url="/audio.mp3" type="audio/mpeg" length="2048"/></item></channel></rss>)";
    const QUrl base("https://example.invalid/feed");
    QList<FeedArticle> items;
    check(parseFeed(rss,base,items) && items.size()==1 && items.first().date.isValid() &&
          items.first().enclosureLength==2048 && items.first().link.path()=="/episode", "RSS date, relative link and enclosure");
    const QByteArray atom = R"xml(<feed xmlns="http://www.w3.org/2005/Atom" xml:base="/news/"><entry><id>atom1</id>
      <title>Atom article</title><author><name>Author</name><email>ignored@example.invalid</email></author>
      <updated>2026-11-28T12:00:00Z</updated><link href="javascript:alert(1)"/><link href="valid"/>
      <summary type="xhtml"><div xmlns="http://www.w3.org/1999/xhtml"><p>Text<script>bad</script></p></div></summary>
      </entry></feed>)xml";
    check(parseFeed(atom,base,items) && items.size()==1 && items.first().author=="Author" &&
          items.first().summary=="Text" && items.first().link.path()=="/news/valid" && items.first().date.isValid(),
          "Atom author, XHTML text, unsafe link, and date");
    check(!parseFeed("<!DOCTYPE rss [<!ENTITY a SYSTEM 'file:///etc/passwd'>]><rss version='2.0'/>",base,items)
        && items.size()==1, "DTD rejected without replacing previous result");
    check(!parseFeed(QByteArray(2100000,'x'),base,items) && !parseFeed("<rss>",base,items),
          "oversized and unsupported XML rejected");
    check(!feedUrlAllowed(QUrl("http://example.invalid")) &&
          !feedUrlAllowed(QUrl("https://user:secret@example.invalid/")), "remote cleartext and URL credentials rejected");

    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost)) return 1;
    int requests = 0;
    QByteArray response = rss;
    QObject::connect(&server,&QTcpServer::newConnection,&app,[&] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket,&QTcpSocket::readyRead,socket,[&,socket] {
            QByteArray request = socket->property("request").toByteArray()+socket->readAll();
            socket->setProperty("request",request);
            if (!request.contains("\r\n\r\n")) return;
            ++requests;
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(response.size()) +
                          "\r\nConnection: close\r\n\r\n" + response.left(32));
            QTimer::singleShot(15,socket,[&,socket] { socket->write(response.mid(32)); socket->disconnectFromHost(); });
        });
    });
    const auto url = QString("http://127.0.0.1:%1/feed").arg(server.serverPort());
    QSettings().setValue("fellowship/feed-directory",QVariantList{QVariantMap{{"id","fixture"},{"name","Test feed"},{"url",url}}});
    const auto wait = [] {
        QEventLoop loop;
        QTimer::singleShot(300,&loop,&QEventLoop::quit);
        loop.exec();
    };
    ScriptureEngine engine;
    check(engine.open(QString::fromLocal8Bit(argv[1])),"qualified Scripture available");
    const auto click = [&](QWidget &window, const QString &text) {
        for (auto *b : window.findChildren<QPushButton *>())
            if (b->text()==text && b->isEnabled()) { b->click(); return true; }
        return false;
    };
    {
        FeedWorkspace window(engine,nullptr);
        auto *list = window.findChild<QListWidget *>();
        wait();
        check(requests==0 && list->count()==0,"startup performs no refresh");
        check(click(window,"Refresh"),"explicit refresh");
        wait();
        const bool received = requests==1 && list->count()==1;
        check(received && list->item(0)->text().contains("New episode"),"fragmented loopback article displayed");
        bool preview = false, plain = false;
        for (auto *field : window.findChildren<QPlainTextEdit *>()) {
            preview |= field->toPlainText().contains("God so loved");
            plain |= field->toPlainText()=="John 3:16";
        }
        check(preview && plain,"HTML reduced to plain text and Scripture preview stays local");
        bool saved = false;
        window.savePassage = [&](const QString &edition,const ScriptureReference &ref) {
            saved = edition=="engwebp" && ref.book=="JHN" && ref.chapter==3 && ref.firstVerse=="16";
        };
        check(click(window,"Save reference to Study") && saved,"explicit Study reference action");
        check(click(window,"Mark read") && click(window,"Favorite"),"mark read and favorite");
    }
    FeedWorkspace reopened(engine,nullptr);
    auto *list = reopened.findChild<QListWidget *>();
    check(list->count()==1 && list->item(0)->text()=="★ New episode","offline cache and flags survive reopening");
    auto *search = reopened.findChild<QLineEdit *>();
    search->setText("missing term");
    check(list->count()==0,"article search filters the offline cache");
    search->setText("John");
    check(list->count()==1,"article search includes article summaries");
    search->clear();
    response = "<broken>";
    check(click(reopened,"Refresh"),"explicit failed refresh");
    wait();
    check(requests==2 && list->count()==1 && list->item(0)->text()=="★ New episode","failed refresh preserves cache");
    return failures ? 1 : 0;
}
