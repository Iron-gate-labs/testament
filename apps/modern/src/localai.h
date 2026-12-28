#pragma once

#include <QObject>
#include <QString>

class QNetworkAccessManager;

class LocalAi : public QObject {
    Q_OBJECT
public:
    explicit LocalAi(QObject *parent = nullptr);
    static bool enabled();
    static QString endpoint();
    static QString model();
    void ask(const QString &question, const QString &scriptureContext);

signals:
    void finished(const QString &labeledAnswer);
    void failed(const QString &reason);

private:
    QNetworkAccessManager *network = nullptr;
};
