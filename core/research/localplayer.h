#pragma once
#include "localmedia.h"
#include <QObject>
#include <QProcess>

class LocalPlayer : public QObject {
    Q_OBJECT
public:
    explicit LocalPlayer(QObject *parent=nullptr);
    ~LocalPlayer() override;
    bool play(const LocalMedia &media);
    void stop();
    bool busy() const { return process.state()!=QProcess::NotRunning; }
signals:
    void status(const QString &message, bool active);
private:
    QProcess process;
    bool reportsError=false, stopping=false;
};
