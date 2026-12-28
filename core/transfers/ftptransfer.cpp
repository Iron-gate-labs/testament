#include "ftptransfer.h"
#include "sftpclient.h"

namespace {
constexpr qsizetype bufferLimit=128*1024;

bool plain(const QString &value) {
    if (value.toUtf8().size()>512) return false;
    for (const auto ch:value)
        if (ch.category()==QChar::Other_Control) return false;
    return true;
}
}

bool FtpTransfer::validUrl(const QUrl &url) {
    if ((url.scheme()!="ftp" && url.scheme()!="ftps") || !url.isValid() ||
        url.host().isEmpty() || url.port()==0 || url.hasQuery() || url.hasFragment() ||
        url.toEncoded().size()>4096 || (url.scheme()=="ftp" && !url.userInfo().isEmpty()) ||
        !plain(url.userName()) || !plain(url.password()) ||
        (!url.password().isEmpty() && url.userName().isEmpty())) return false;
    const auto path=url.path(QUrl::FullyEncoded);
    if (!path.startsWith('/')) return false;
    for (const auto &encoded : path.mid(1).split('/')) {
        const auto name=QUrl::fromPercentEncoding(encoded.toLatin1());
        if (!SftpClient::safeLeaf(name) || name.contains(';')) return false;
    }
    return true;
}

FtpTransfer::~FtpTransfer() {
    if (multi && easy) curl_multi_remove_handle(multi,easy);
    if (easy) curl_easy_cleanup(easy);
    if (multi) curl_multi_cleanup(multi);
}

bool FtpTransfer::start(QUrl url) {
    if (easy || !validUrl(url)) return false;
    static const auto initialized=curl_global_init(CURL_GLOBAL_DEFAULT);
    if (initialized!=CURLE_OK || !(curl_version_info(CURLVERSION_NOW)->features & CURL_VERSION_ASYNCHDNS))
        return false;
    easy=curl_easy_init();
    multi=curl_multi_init();
    if (!easy || !multi) return false;
    const bool secure=url.scheme()=="ftps";
    auto user=url.userName().toUtf8(), password=url.password().toUtf8();
    url.setUserInfo({});
    const auto address=url.toEncoded();
    const auto caBundle=qgetenv("CURL_CA_BUNDLE");
    const bool configured=
        curl_easy_setopt(easy,CURLOPT_URL,address.constData())==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_PROTOCOLS_STR,secure?"ftps":"ftp")==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_FOLLOWLOCATION,0L)==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_PROXY,"")==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_NETRC,long(CURL_NETRC_IGNORED))==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_NOSIGNAL,1L)==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_FTP_USE_EPSV,1L)==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_FTP_SKIP_PASV_IP,1L)==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_USE_SSL,long(secure?CURLUSESSL_ALL:CURLUSESSL_NONE))==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_SSL_VERIFYPEER,1L)==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_SSL_VERIFYHOST,2L)==CURLE_OK &&
        (!secure || caBundle.isEmpty() || curl_easy_setopt(easy,CURLOPT_CAINFO,caBundle.constData())==CURLE_OK) &&
        curl_easy_setopt(easy,CURLOPT_CONNECTTIMEOUT,10L)==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_FTP_RESPONSE_TIMEOUT,12L)==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_MAXFILESIZE_LARGE,curl_off_t(512)*1024*1024)==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_WRITEFUNCTION,&FtpTransfer::receive)==CURLE_OK &&
        curl_easy_setopt(easy,CURLOPT_WRITEDATA,this)==CURLE_OK &&
        (user.isEmpty() || (secure && curl_easy_setopt(easy,CURLOPT_USERNAME,user.constData())==CURLE_OK &&
                                     curl_easy_setopt(easy,CURLOPT_PASSWORD,password.constData())==CURLE_OK));
    password.fill('\0');
    return configured && curl_multi_add_handle(multi,easy)==CURLM_OK;
}

size_t FtpTransfer::receive(char *data,size_t size,size_t count,void *context) {
    auto &self=*static_cast<FtpTransfer *>(context);
    const auto length=size*count;
    if (length>size_t(bufferLimit)) return 0;
    if (length>size_t(bufferLimit-self.buffer.size())) {
        self.paused=true;
        return CURL_WRITEFUNC_PAUSE;
    }
    self.buffer.append(data,qsizetype(length));
    return length;
}

bool FtpTransfer::step(QByteArray &bytes,bool &finished,QString &error) {
    if (paused) {
        paused=false;
        if (curl_easy_pause(easy,CURLPAUSE_CONT)!=CURLE_OK) {
            error="Could not continue the FTP data connection.";
            return false;
        }
    }
    int running=0;
    if (curl_multi_perform(multi,&running)!=CURLM_OK) {
        error="The FTP transfer could not continue.";
        return false;
    }
    bytes.swap(buffer);
    int remaining=0;
    while (auto *message=curl_multi_info_read(multi,&remaining)) {
        if (message->msg!=CURLMSG_DONE) continue;
        finished=true;
        if (message->data.result==CURLE_OK) return true;
        error=message->data.result==CURLE_PEER_FAILED_VERIFICATION
            ? QString("FTPS certificate or hostname verification failed.")
            : QString("FTP transfer failed: %1").arg(QString::fromLatin1(curl_easy_strerror(message->data.result)));
        return false;
    }
    return true;
}
