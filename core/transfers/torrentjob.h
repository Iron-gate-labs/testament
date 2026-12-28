#pragma once
#include <QObject>
#include <QStringList>
#include <memory>

struct TorrentFile {
    QString name;
    qint64 size = 0;
};
class TorrentJob final : public QObject {
    Q_OBJECT
public:
    explicit TorrentJob(QObject *parent = nullptr);
    ~TorrentJob() override;
    bool load(const QByteArray &bytes);
    bool inspectMagnet(const QString &magnet);
    QList<TorrentFile> files() const;
    QString fingerprint() const;
    QString error() const;
    bool fetchMetadata(int peerPort);
    bool start(const QString &stage, const QList<int> &selected, int peerPort, bool allowSeeding = false);
    bool active() const;
    void pause(bool paused);
    void cancel();
signals:
    void metadataAvailable(const QByteArray &bytes);
    void updated(const QString &state, int progress, qint64 down, qint64 up, int speed, int peers);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    void tick();
    void prepareSession();
};
