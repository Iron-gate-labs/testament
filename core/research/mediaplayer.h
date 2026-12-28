#pragma once
#include <QObject>
#include <QByteArray>
#include <memory>
#include "localmedia.h"

class MediaPlayer : public QObject {
    Q_OBJECT
public:
    enum class State { Stopped, Opening, Playing, Paused, Finished, Error };
    explicit MediaPlayer(QObject *parent=nullptr, bool headless=false);
    ~MediaPlayer() override;
    bool available() const;
    bool open(const LocalMedia &item);
    struct VideoFrame {
        QByteArray pixels;
        int width=0, height=0, stride=0;
    };
    void enableEmbeddedVideo();
    void setVideoPresentation(bool visible);
    VideoFrame takeVideoFrame();
    bool setPlaybackRate(float multiplier);
    bool addLocalSubtitle(const QString &path);
    void pause(bool paused);
    void stop();
    void seek(qint64 milliseconds);
    void volume(int level);
    void mute(bool muted);
    struct AudioState {
        int tracks=-1, selected=-1, volume=-1, muted=-1;
        QByteArray device;
    };
    AudioState audioState() const;
    bool seekable() const;
    qint64 position() const;
    qint64 duration() const;
    State state() const;
signals:
    void updated();
private:
    struct Backend;
    std::unique_ptr<Backend> backend;
};
