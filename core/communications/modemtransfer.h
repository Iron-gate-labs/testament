#pragma once
#include <QProcess>
#include <QTimer>

class ModemTransfer final : public QObject {
    Q_OBJECT
public:
    explicit ModemTransfer(QObject *parent = nullptr);
    ~ModemTransfer() override;
    bool start(const QString &protocol, bool receiving, const QString &path);
    bool active() const { return process.state() != QProcess::NotRunning; }
    void receive(const QByteArray &bytes);
    void cancel();
signals:
    void transmit(const QByteArray &bytes);
    void progress(qint64 incoming, qint64 outgoing);
    void finished(bool success, const QString &message);
private:
    void abort(const QString &message);
    QProcess process;
    QTimer deadline;
    QString failure;
    qint64 incoming = 0, outgoing = 0;
};
