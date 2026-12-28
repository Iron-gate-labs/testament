#include "nntpclient.h"
#include "ircclient.h"

#include <QHostAddress>
#include <QNetworkProxy>
#include <QRegularExpression>
#include <QSslSocket>
#include <QElapsedTimer>
#include <algorithm>

namespace {
constexpr int maxLine = 32768;
constexpr int maxBlock = 2 * 1024 * 1024;
constexpr int maxGroups = 6000;
constexpr int maxHeaders = 200;

bool groupNameValid(const QString &name) {
    static const QRegularExpression syntax("^[A-Za-z0-9_+-]+(?:\\.[A-Za-z0-9_+-]+)*$");
    return name.size() <= 200 && syntax.match(name).hasMatch();
}
}

NntpClient::NntpClient(QObject *parent) : QObject(parent), socket(new QSslSocket(this)) {
    socket->setProxy(QNetworkProxy::NoProxy);
    socket->setPeerVerifyMode(QSslSocket::VerifyPeer);
    socket->setReadBufferSize(2 * maxLine);
    deadline.setSingleShot(true);
    overall.setSingleShot(true);
    connect(&overall,&QTimer::timeout,this,[this] { fail("Usenet transfer exceeded its time limit."); });
    connect(&deadline,&QTimer::timeout,this,[this] { fail("Usenet request timed out."); });
    connect(socket,&QIODevice::readyRead,this,&NntpClient::read);
    connect(socket,&QSslSocket::sslErrors,this,[this] { fail("Usenet TLS certificate verification failed."); });
    connect(socket,&QAbstractSocket::errorOccurred,this,[this] {
        if (state != State::Offline) fail("Usenet connection failed. Check the server, port, and TLS settings.");
    });
    connect(socket,&QAbstractSocket::disconnected,this,[this] {
        if (state != State::Offline) fail("Usenet server disconnected.");
    });
}

bool NntpClient::start(const QString &host, int port, bool tls, QByteArray user, QByteArray secret) {
    const auto validLogin=[](const QByteArray &bytes) {
        return bytes.size()<=512 && std::all_of(bytes.begin(),bytes.end(),[](unsigned char ch) { return ch>32 && ch<127; });
    };
    if (user.isEmpty()!=secret.isEmpty() || (!tls && !user.isEmpty()) ||
        !validLogin(user) || !validLogin(secret)) return false;
    if (state != State::Offline || !networkHostValid(host) || port < 1 || port > 65535 ||
        (!tls && !QHostAddress(host).isLoopback())) return false;
    username=std::move(user);
    password=std::move(secret);
    postingAllowed=false;
    loginRequired=!username.isEmpty();
    loggedIn=false;
    readerSettled=false;
    groupsTruncated=false;
    state = State::Greeting;
    deadline.start(15000);
    emit status("Connecting to Usenet…",false);
    if (tls) socket->connectToHostEncrypted(host,quint16(port));
    else socket->connectToHost(host,quint16(port));
    return true;
}

void NntpClient::stop() { fail("Usenet disconnected."); }

void NntpClient::clearLogin() {
    username.clear();
    password.fill('\0');
    password.clear();
}

void NntpClient::fail(const QString &message) {
    const bool uncertain=state==State::PostResult;
    const bool posting=uncertain || state==State::PostReady;
    postWire.clear();
    clearLogin();
    selectedGroup.clear();
    state = State::Offline;
    deadline.stop();
    overall.stop();
    socket->abort();
    block.clear();
    multiline = false;
    emit status(uncertain ? "Posting delivery uncertain. Check the server before sending again." : message,false);
    if (posting) emit postResult(false);
}

void NntpClient::continueAfterReader() {
    if (loginRequired && !loggedIn) {
        if (!socket->isEncrypted()) { fail("Usenet authentication requires verified TLS."); return; }
        send("AUTHINFO USER "+username, State::AuthUser);
        return;
    }
    clearLogin();
    send("CAPABILITIES", State::Capabilities);
}

void NntpClient::ready(const QString &message) {
    state = State::Idle;
    deadline.stop();
    emit status(message,true);
}

void NntpClient::send(const QByteArray &command, State next) {
    state = next;
    multiline = false;
    block.clear();
    blockBytes = 0;
    deadline.start(15000);
    if (socket->write(command + "\r\n") != command.size()+2) fail("Unable to send the Usenet request.");
    else emit status("Receiving Usenet data…",false);
}

bool NntpClient::listGroups(const QString &pattern) {
    static const QRegularExpression safe(R"(^[A-Za-z0-9][A-Za-z0-9._+-]{0,125}\*?\z)");
    if (state != State::Idle || (!pattern.isEmpty() && !safe.match(pattern).hasMatch())) return false;
    send(pattern.isEmpty() ? QByteArray("LIST ACTIVE") : "LIST ACTIVE " + pattern.toLatin1(), State::Groups);
    return true;
}

bool NntpClient::selectGroup(const QString &name) {
    if (state != State::Idle || !groupNameValid(name)) return false;
    selectedGroup.clear();
    requestedGroup=name;
    lowArticle = highArticle = articleCount = 0;
    send("GROUP " + name.toLatin1(),State::Group);
    return true;
}

void NntpClient::setOverviewPageSize(int size) {
    pageSize = qBound(20, size, 500);
}

bool NntpClient::requestOverview(quint64 first, quint64 last) {
    if (state != State::Idle || selectedGroup.isEmpty() || !first || last < first) return false;
    if (lowArticle && first < lowArticle) first = lowArticle;
    if (highArticle && last > highArticle) last = highArticle;
    if (last < first) return false;
    if (last - first + 1 > quint64(pageSize)) last = first + quint64(pageSize) - 1;
    overviewRange = QByteArray::number(first) + '-' + QByteArray::number(last);
    send("OVER " + overviewRange, State::Overview);
    return true;
}

bool NntpClient::validGroup(const QString &name) { return groupNameValid(name); }

bool NntpClient::validMessageId(const QString &id) {
    static const QRegularExpression syntax(R"(^<[!-;=?-~]+@[!-;=?-~]+>\z)");
    return id.size()<=250 && id.count('@')==1 && syntax.match(id).hasMatch();
}

bool NntpClient::streamArticle(const QString &id) {
    if (!isIdle() || !socket->isEncrypted() || !validMessageId(id)) return false;
    articleId=id;
    overall.start(30*60*1000);
    send("ARTICLE "+id.toLatin1(),State::StreamArticle);
    return true;
}

bool NntpClient::readArticle(quint64 number,const QString &expectedId) {
    if (state != State::Idle || number == 0) return false;
    articleNumber = number;
    articleId=expectedId;
    send("ARTICLE " + QByteArray::number(number),State::Article);
    return true;
}

bool NntpClient::canPost() const {
    return isIdle() && postingAllowed && socket->isEncrypted();
}

bool NntpClient::validPost(const QString &group,const QString &author,const QString &subject,
                           const QString &body,const QString &reference) {
    const auto header=[](const QString &text) {
        return !text.trimmed().isEmpty() && text.toUtf8().size()<=350 &&
            std::all_of(text.begin(),text.end(),[](QChar ch) { return ch.unicode()>=32 && ch.unicode()<127; });
    };
    static const QRegularExpression email(R"(^[A-Za-z0-9_.+%-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}$)");
    static const QRegularExpression id(R"(^<[!-;=?-~]+@[!-;=?-~]+>$)");
    if (!groupNameValid(group) || !header(author) || !email.match(author).hasMatch() || !header(subject) ||
        (!reference.isEmpty() && (!header(reference) || !id.match(reference).hasMatch())) ||
        body.trimmed().isEmpty() || body.toUtf8().size()>64*1024) return false;
    for (const auto &line:body.split('\n'))
        if (line.toUtf8().size()>900 || std::any_of(line.begin(),line.end(),[](QChar ch) {
            return ch.category()==QChar::Other_Control && ch!=QChar('\t');
        })) return false;
    return true;
}

bool NntpClient::post(const QString &group,const QString &author,const QString &subject,
                      const QString &body,const QString &reference) {
    if (!canPost() || !validPost(group,author,subject,body,reference)) return false;
    postWire="From: "+author.toLatin1()+"\r\nNewsgroups: "+group.toLatin1()+
             "\r\nSubject: "+subject.toLatin1()+"\r\n";
    if (!reference.isEmpty()) postWire+="References: "+reference.toLatin1()+"\r\n";
    postWire+="Content-Type: text/plain; charset=UTF-8\r\nContent-Transfer-Encoding: 8bit\r\n\r\n";
    for (const auto &row:body.split('\n')) {
        if (row.startsWith('.')) postWire+='.';
        postWire+=row.toUtf8()+"\r\n";
    }
    postWire+=".\r\n";
    send("POST",State::PostReady);
    return true;
}

void NntpClient::read() {
    int lines=0;
    while (state != State::Offline && socket->canReadLine()) {
        if (++lines>512 && state==State::StreamArticle) {
            QTimer::singleShot(0,this,&NntpClient::read);
            return;
        }
        auto line = socket->readLine(maxLine + 2);
        if (!line.endsWith("\r\n") || line.size() > maxLine) {
            fail("Invalid or oversized Usenet line.");
            return;
        }
        line.chop(2);
        if (!multiline) {
            handleStatus(line);
            continue;
        }
        if (line == ".") {
            multiline = false;
            if (state==State::StreamArticle) {
                overall.stop();
                ready();
                emit streamComplete();
            } else finishBlock();
            continue;
        }
        if (line.startsWith("..")) line.remove(0,1);
        if (state==State::StreamArticle) {
            deadline.start(15000);
            emit streamedLine(line);
            continue;
        }
        blockBytes += line.size()+2;
        if (blockBytes > maxBlock) { fail("Usenet response exceeds 2 MiB."); return; }
        const int limit = state == State::Groups ? maxGroups : state == State::Article ? 30000 : maxHeaders;
        if (state == State::Article && block.size() >= limit) {
            fail("Usenet article contains too many lines.");
            return;
        }
        if (block.size() < limit) block.append(line);
        else if (state == State::Groups) groupsTruncated = true;
    }
    if (state != State::Offline && socket->bytesAvailable() >= maxLine) fail("Oversized Usenet line.");
}

void NntpClient::handleStatus(const QByteArray &line) {
    bool valid = false;
    const int code = line.left(3).toInt(&valid);
    if (!valid || line.size() < 3 || (line.size() > 3 && line.at(3) != ' ')) {
        fail("Malformed Usenet response."); return;
    }
    if (state == State::Greeting) {
        if (code == 200 || code == 201) {
            postingAllowed=code==200;
            send("MODE READER", State::ModeReader);
        }
        else fail(QString("Usenet server refused the connection (%1).").arg(code));
        return;
    }
    if (state == State::ModeReader) {
        if (code == 200 || code == 201 || code == 500 || code == 501 || code == 502) {
            readerSettled = true;
            continueAfterReader();
        } else if (code == 480 && loginRequired && !loggedIn) {
            if (!socket->isEncrypted()) { fail("Usenet authentication requires verified TLS."); return; }
            send("AUTHINFO USER "+username, State::AuthUser);
        } else if (code == 480) {
            fail("This Usenet server requires a TLS login before reader mode.");
        } else fail(QString("Usenet reader mode was refused (%1).").arg(code));
        return;
    }
    if (state == State::AuthUser || state == State::AuthPass) {
        if (state == State::AuthUser && code == 381 && socket->isEncrypted()) {
            send("AUTHINFO PASS "+password,State::AuthPass);
            password.fill('\0');
            password.clear();
        } else if (code == 281) {
            loggedIn = true;
            password.fill('\0');
            password.clear();
            if (!readerSettled) send("MODE READER", State::ModeReader);
            else {
                clearLogin();
                send("CAPABILITIES",State::Capabilities);
            }
        } else fail("Usenet authentication rejected.");
        return;
    }
    if (state == State::Capabilities) {
        if (code==101) { multiline=true; return; }
        if (code==500 || code==501) {
            emit capabilities({},postingAllowed);
            ready();
        } else fail(QString("Usenet capability discovery declined (%1).").arg(code));
        return;
    }
    if (state == State::Idle) {
        fail("Unexpected Usenet server response.");
        return;
    }
    if (code == 400 || code == 205) {
        fail(QString("Usenet server closed the session (%1).").arg(code));
        return;
    }
    if (code == 480 && (state == State::Groups || state == State::Group || state == State::Article)) {
        ready("This request requires a TLS login. Disconnect and choose Connect with TLS login to continue.");
        return;
    }
    if (state == State::PostReady && code==340) {
        state=State::PostResult;
        deadline.start(15000);
        if (socket->write(postWire)!=postWire.size()) { fail("Unable to send the article."); return; }
        postWire.clear();
        return;
    }
    if (state == State::PostReady || state == State::PostResult) {
        const auto accepted=state==State::PostResult && code==240;
        postWire.clear();
        if (state==State::PostResult && code!=240 && code!=441) {
            fail("Unexpected posting response.");
            return;
        }
        const auto message=accepted ? QString("Article accepted by the server.") :
            QString("Article was rejected (%1). Draft retained.").arg(code);
        ready(message);
        emit postResult(accepted);
        return;
    }
    if (state==State::StreamArticle) {
        if (code==220 && QString::fromLatin1(line.simplified().split(' ').value(2))==articleId)
            multiline=true;
        else if (code==430) {
            overall.stop();
            ready();
            emit streamMissing();
        }
        else fail("Usenet server rejected retrieval or supplied a different Message-ID.");
        return;
    }
    if (state == State::Article && code == 220 &&
        (line.simplified().split(' ').value(1).toULongLong() != articleNumber ||
         (!articleId.isEmpty() && QString::fromLatin1(line.simplified().split(' ').value(2))!=articleId))) {
        fail("Usenet server supplied an unexpected article.");
        return;
    }
    if ((state == State::Groups && code == 215) ||
        ((state == State::Overview || state == State::LegacyOverview) && code == 224) ||
        (state == State::Article && code == 220)) {
        multiline = true;
        return;
    }
    if (state == State::Overview && (code == 500 || code == 501)) {
        send("XOVER " + overviewRange,State::LegacyOverview);
        return;
    }
    if (state == State::Group && code == 211) {
        const auto fields = line.simplified().split(' ');
        bool validCount = false, validLow = false, validHigh = false;
        const auto count = fields.value(1).toULongLong(&validCount);
        const auto low = fields.value(2).toULongLong(&validLow);
        const auto high = fields.value(3).toULongLong(&validHigh);
        if (QString::fromLatin1(fields.value(4))!=requestedGroup || !validCount || !validLow || !validHigh || (count && (!low || high < low))) {
            fail("Invalid Usenet group range."); return;
        }
        selectedGroup=requestedGroup;
        lowArticle = low;
        highArticle = high;
        articleCount = count;
        emit groupRange(selectedGroup, low, high, count);
        if (!count) {
            emit headers({});
            ready("The group is empty.");
            return;
        }
        const auto span = high >= low ? high - low + 1 : 0;
        const auto first = span > quint64(pageSize) ? high - quint64(pageSize) + 1 : low;
        overviewRange = QByteArray::number(first) + '-' + QByteArray::number(high);
        send("OVER " + overviewRange,State::Overview);
        return;
    }
    ready(QString("Usenet request declined (%1).").arg(code));
}

void NntpClient::finishBlock() {
    if (state == State::Capabilities) {
        QStringList result;
        for (const auto &line : block)
            result.append(QString::fromLatin1(line.simplified().split(' ').value(0)).left(32));
        postingAllowed=result.contains("POST");
        emit capabilities(result,postingAllowed);
    } else if (state == State::Groups) {
        QStringList names;
        for (const auto &line : block) {
            const auto name = QString::fromLatin1(line.split(' ').value(0));
            if (groupNameValid(name)) names.append(name);
        }
        emit groups(names);
        if (groupsTruncated) {
            block.clear();
            ready(QString("The server listed more than %1 groups. Only the first %1 are shown. Search a narrower name.")
                      .arg(maxGroups));
            groupsTruncated = false;
            return;
        }
    } else if (state == State::Overview || state == State::LegacyOverview) {
        QList<NewsHeader> result;
        for (const auto &line : block) {
            const auto fields = line.split('\t');
            bool ok = false;
            const auto number = fields.value(0).toULongLong(&ok);
            if (!ok || !number || fields.size() < 6) continue;
            result.append({number,QString::fromUtf8(fields.at(1)).left(500),QString::fromUtf8(fields.at(2)).left(250),
                QString::fromUtf8(fields.at(3)).left(80),QString::fromLatin1(fields.at(4)).left(512),
                QString::fromLatin1(fields.at(5).left(4096)).simplified().split(' ',Qt::SkipEmptyParts)});
        }
        emit headers(result);
    } else if (state == State::Article) {
        QStringList lines;
        bool body = false;
        for (const auto &line : block) {
            if (body) lines.append(QString::fromUtf8(line));
            else if (line.isEmpty()) body = true;
        }
        emit rawArticle(articleNumber,block.join('\n'));
        emit article(articleNumber,lines.join('\n'));
    }
    block.clear();
    ready();
}
