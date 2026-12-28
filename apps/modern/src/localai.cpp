#include "localai.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrl>

LocalAi::LocalAi(QObject *parent) : QObject(parent), network(new QNetworkAccessManager(this)) {}

bool LocalAi::enabled() {
    return QSettings().value("ai/enabled", false).toBool()
        && !QSettings().value("ai/endpoint").toString().trimmed().isEmpty();
}

QString LocalAi::endpoint() {
    return QSettings().value("ai/endpoint", "http://127.0.0.1:11434").toString().trimmed();
}

QString LocalAi::model() {
    return QSettings().value("ai/model", "llama3.2").toString().trimmed();
}

void LocalAi::ask(const QString &question, const QString &scriptureContext) {
    if (!enabled()) {
        emit failed(tr("Local AI is disabled. Enable it in Settings and set a local endpoint."));
        return;
    }
    const QUrl url(endpoint());
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
        emit failed(tr("The local AI endpoint is not a valid HTTP URL."));
        return;
    }
    const auto host = url.host();
    const bool local = host == "127.0.0.1" || host == "localhost" || host == "::1";
    if (!local && !QSettings().value("ai/allowRemote", false).toBool()) {
        emit failed(tr("Remote AI endpoints stay blocked until you allow them in Settings."));
        return;
    }
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setTransferTimeout(30000);
    QJsonObject payload;
    QByteArray body;
    const auto prompt = QStringLiteral(
        "You are an optional study assistant inside Testament. "
        "Never invent Bible verses. Quote only the supplied Scripture context. "
        "Label every explanation as AI-generated. Do not claim to speak for God.\n\n"
        "Scripture context:\n%1\n\nQuestion:\n%2").arg(scriptureContext, question);
    if (url.path().contains("/v1/")) {
        payload = QJsonObject{
            {"model", model()},
            {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt}}}}
        };
        body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    } else {
        auto generate = url;
        if (!generate.path().endsWith("/api/generate")) {
            generate.setPath("/api/generate");
            request.setUrl(generate);
        }
        payload = QJsonObject{{"model", model()}, {"prompt", prompt}, {"stream", false}};
        body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    }
    auto *reply = network->post(request, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit failed(tr("Local AI request failed: %1").arg(reply->errorString()));
            return;
        }
        const auto document = QJsonDocument::fromJson(reply->readAll());
        const auto object = document.object();
        QString text = object.value("response").toString();
        if (text.isEmpty()) {
            const auto choices = object.value("choices").toArray();
            if (!choices.isEmpty())
                text = choices.first().toObject().value("message").toObject().value("content").toString();
        }
        if (text.trimmed().isEmpty()) {
            emit failed(tr("The local AI endpoint returned no text."));
            return;
        }
        emit finished(tr("AI-generated explanation — not Scripture:\n\n%1").arg(text.trimmed()));
    });
}
