#pragma once

#include <QByteArray>
#include <QUrl>
#include <curl/curl.h>

class FtpTransfer {
public:
    FtpTransfer() = default;
    ~FtpTransfer();
    FtpTransfer(const FtpTransfer &) = delete;
    FtpTransfer &operator=(const FtpTransfer &) = delete;

    static bool validUrl(const QUrl &url);
    bool start(QUrl url);
    bool step(QByteArray &bytes, bool &finished, QString &error);

private:
    CURL *easy = nullptr;
    CURLM *multi = nullptr;
    QByteArray buffer;
    bool paused = false;
    static size_t receive(char *data, size_t size, size_t count, void *context);
};
