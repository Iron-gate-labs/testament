#pragma once
#include <QProcess>
#include <QTimer>

class MediaProbe final : public QObject {
    Q_OBJECT
public:
    explicit MediaProbe(QObject *parent = nullptr);
    ~MediaProbe() override;
    bool start(const QString &path);
    void cancel();
signals:
    void finished(const QString &description, const QString &error);
private:
    QProcess process;
    QTimer deadline;
    QByteArray output;
    QString failure;
};
