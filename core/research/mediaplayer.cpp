#include <QFileInfo>
#include <QUrl>
#include "mediaplayer.h"
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <atomic>
#include <cstring>
#include <utility>
#include <QTimer>
#ifdef TESTAMENT_LIBVLC
#include <vlc/vlc.h>
#endif

struct MediaPlayer::Backend {
    QTimer poll;
    QFile file;
    State current=State::Stopped;
    int level=100;
    bool muted=false;
    float rate=1.0f;
    std::atomic_bool presentVideo{false};
    QMutex videoMutex;
    VideoFrame frame;
#ifdef TESTAMENT_LIBVLC
    VideoFrame callbackBuffer;
    qsizetype callbackOffset=0;
    qsizetype callbackBytes=0;
#endif
#ifdef TESTAMENT_LIBVLC
    libvlc_instance_t *instance=nullptr;
    libvlc_media_player_t *player=nullptr;
#endif
};

MediaPlayer::MediaPlayer(QObject *parent,bool headless) : QObject(parent),backend(std::make_unique<Backend>())
{
#ifdef TESTAMENT_LIBVLC
    const char *options[]={"--ignore-config","--no-video-title-show","--no-media-library",
                           "--no-metadata-network-access","--no-lua","--aout=dummy","--vout=dummy"};
    backend->instance=libvlc_new(headless ? 7 : 5,options);
    if (backend->instance) backend->player=libvlc_media_player_new(backend->instance);
    backend->poll.setInterval(150);
    connect(&backend->poll,&QTimer::timeout,this,[this] {
        switch (libvlc_media_player_get_state(backend->player)) {
        case libvlc_Playing:
            if (backend->current==State::Opening) {
                volume(backend->level);
                mute(backend->muted);
                libvlc_media_player_set_rate(backend->player,backend->rate);
            }
            backend->current=State::Playing;
            break;
        case libvlc_Paused: backend->current=State::Paused; break;
        case libvlc_Ended: backend->current=State::Finished; backend->poll.stop(); break;
        case libvlc_Error: backend->current=State::Error; backend->poll.stop(); break;
        default: break;
        }
        emit updated();
    });
#else
    Q_UNUSED(headless);
#endif
}

MediaPlayer::~MediaPlayer()
{
    backend->poll.stop();
#ifdef TESTAMENT_LIBVLC
    if (backend->player) {
        libvlc_media_player_stop(backend->player);
        libvlc_media_player_release(backend->player);
    }
    if (backend->instance) libvlc_release(backend->instance);
#endif
}

bool MediaPlayer::available() const
{
#ifdef TESTAMENT_LIBVLC
    return backend->player;
#else
    return false;
#endif
}

void MediaPlayer::enableEmbeddedVideo()
{
#ifdef TESTAMENT_LIBVLC
    if (!available()) return;
    libvlc_video_set_callbacks(backend->player,
        [](void *opaque, void **planes) -> void * {
            auto *back=static_cast<Backend *>(opaque);
            back->videoMutex.lock();
            *planes=back->callbackBuffer.pixels.data()+back->callbackOffset;
            return back;
        },
        [](void *opaque, void *, void *const *) {
            static_cast<Backend *>(opaque)->videoMutex.unlock();
        },
        [](void *opaque, void *) {
            auto *back=static_cast<Backend *>(opaque);
            if (!back->presentVideo.load()) return;
            QMutexLocker lock(&back->videoMutex);
            const auto &buffer=back->callbackBuffer;
            if (!back->callbackBytes) return;
            back->frame={QByteArray(buffer.pixels.constData()+back->callbackOffset,back->callbackBytes),
                         buffer.width,buffer.height,buffer.stride};
        },backend.get());
    libvlc_video_set_format_callbacks(backend->player,
        [](void **opaque, char *chroma, unsigned *width, unsigned *height,
           unsigned *pitch, unsigned *lines) -> unsigned {
            if (!*width || !*height) return 0;
            constexpr unsigned maxWidth=1920, maxHeight=1080;
            const auto scale=qMin(1.0,qMin(double(maxWidth)/double(*width),double(maxHeight)/double(*height)));
            *width=qMax(1u,unsigned(*width*scale));
            *height=qMax(1u,unsigned(*height*scale));
            *pitch=(*width*4+63)&~63u;
            *lines=(*height+31)&~31u;
            std::memcpy(chroma,"RV32",4);
            auto *back=static_cast<Backend *>(*opaque);
            QMutexLocker lock(&back->videoMutex);
            back->callbackBytes=qsizetype(*pitch)* *lines;
            back->callbackBuffer={QByteArray(back->callbackBytes+63, '\0'),
                                  int(*width),int(*height),int(*pitch)};
            const auto address=reinterpret_cast<quintptr>(back->callbackBuffer.pixels.constData());
            back->callbackOffset=qsizetype((64-(address&63))&63);
            return 1;
        },
        [](void *opaque) {
            auto *back=static_cast<Backend *>(opaque);
            QMutexLocker lock(&back->videoMutex);
            back->callbackBuffer={};
            back->callbackOffset=back->callbackBytes=0;
        });
#endif
}

void MediaPlayer::setVideoPresentation(bool visible)
{
    backend->presentVideo.store(visible);
}

MediaPlayer::VideoFrame MediaPlayer::takeVideoFrame()
{
    QMutexLocker lock(&backend->videoMutex);
    return std::exchange(backend->frame,{});
}

bool MediaPlayer::setPlaybackRate(float multiplier)
{
    if (!(multiplier>=0.5f && multiplier<=2.0f)) return false;
#ifdef TESTAMENT_LIBVLC
    if (!available()) return false;
    if ((state()==State::Playing || state()==State::Paused) &&
        libvlc_media_player_set_rate(backend->player,multiplier)!=0) return false;
    backend->rate=multiplier;
    return true;
#else
    return false;
#endif
}

bool MediaPlayer::open(const LocalMedia &item)
{
#ifdef TESTAMENT_LIBVLC
    if (!available() || localPlaybackArguments(item).isEmpty()) return false;
    const QHash<QString,QByteArray> demuxers{
        {"wav","wav"},{"mp3","mp3"},{"flac","flac"},{"ogg","ogg"},{"opus","ogg"},
        {"aac","aac"},{"m4a","mp4"},{"mp4","mp4"},{"mov","mp4"},{"mkv","mkv"},
        {"webm","mkv"},{"avi","avi"},{"ogv","ogg"},{"mpeg","ps"},{"mpg","ps"}
    };
    const auto demuxer=demuxers.value(QFileInfo(item.path).suffix().toLower());
    if (demuxer.isEmpty()) return false;
    stop();
    backend->file.setFileName(item.path);
    if (!backend->file.open(QIODevice::ReadOnly)) return false;
    auto *media=libvlc_media_new_callbacks(backend->instance,
        [](void *opaque,void **data,uint64_t *size) {
            auto *file=static_cast<QFile *>(opaque);
            *data=file;
            *size=file->size();
            return file->seek(0) ? 0 : -1;
        },
        [](void *data,unsigned char *buffer,size_t length) -> ssize_t {
            return static_cast<QFile *>(data)->read(reinterpret_cast<char *>(buffer),qMin(length,size_t(1024*1024)));
        },
        [](void *data,uint64_t offset) {
            auto *file=static_cast<QFile *>(data);
            return offset<=uint64_t(file->size()) && file->seek(qint64(offset)) ? 0 : -1;
        },nullptr,&backend->file);
    if (!media) { backend->file.close(); return false; }
    const auto option=":demux="+demuxer;
    libvlc_media_add_option(media,option.constData());
    libvlc_media_player_set_media(backend->player,media);
    libvlc_media_release(media);
    if (libvlc_media_player_play(backend->player)!=0) {
        stop();
        backend->current=State::Error;
        emit updated();
        return false;
    }
    backend->current=State::Opening;
    backend->poll.start();
    emit updated();
    return true;
#else
    Q_UNUSED(item);
    return false;
#endif
}

void MediaPlayer::stop()
{
    backend->poll.stop();
#ifdef TESTAMENT_LIBVLC
    if (available() && backend->file.isOpen()) {
        libvlc_media_player_stop(backend->player);
        libvlc_media_player_set_media(backend->player,nullptr);
    }
#endif
    backend->file.close();
    {
        QMutexLocker lock(&backend->videoMutex);
        backend->frame={};
    }
    backend->current=State::Stopped;
    emit updated();
}

void MediaPlayer::pause(bool paused)
{
#ifdef TESTAMENT_LIBVLC
    if (state()==State::Playing || state()==State::Paused)
        libvlc_media_player_set_pause(backend->player,paused);
#else
    Q_UNUSED(paused);
#endif
}

void MediaPlayer::seek(qint64 milliseconds)
{
#ifdef TESTAMENT_LIBVLC
    if (seekable()) libvlc_media_player_set_time(backend->player,qBound<qint64>(0,milliseconds,duration()));
#else
    Q_UNUSED(milliseconds);
#endif
}

MediaPlayer::AudioState MediaPlayer::audioState() const
{
    AudioState state;
#ifdef TESTAMENT_LIBVLC
    if (!available()) return state;
    state.tracks=libvlc_audio_get_track_count(backend->player);
    state.selected=libvlc_audio_get_track(backend->player);
    state.volume=libvlc_audio_get_volume(backend->player);
    state.muted=libvlc_audio_get_mute(backend->player);
    if (auto *device=libvlc_audio_output_device_get(backend->player)) {
        state.device=device;
        libvlc_free(device);
    }
#endif
    return state;
}

bool MediaPlayer::seekable() const
{
#ifdef TESTAMENT_LIBVLC
    return available() && duration()>0 && libvlc_media_player_is_seekable(backend->player);
#else
    return false;
#endif
}

qint64 MediaPlayer::position() const
{
#ifdef TESTAMENT_LIBVLC
    if (available()) return qMax<qint64>(0,libvlc_media_player_get_time(backend->player));
#endif
    return 0;
}

qint64 MediaPlayer::duration() const
{
#ifdef TESTAMENT_LIBVLC
    if (available()) return qMax<qint64>(0,libvlc_media_player_get_length(backend->player));
#endif
    return 0;
}

void MediaPlayer::volume(int level)
{
    backend->level=qBound(0,level,100);
#ifdef TESTAMENT_LIBVLC
    if (available()) libvlc_audio_set_volume(backend->player,backend->level);
#endif
}

void MediaPlayer::mute(bool muted)
{
    backend->muted=muted;
#ifdef TESTAMENT_LIBVLC
    if (available()) libvlc_audio_set_mute(backend->player,muted);
#endif
}

MediaPlayer::State MediaPlayer::state() const { return backend->current; }

bool MediaPlayer::addLocalSubtitle(const QString &path) {
#ifdef TESTAMENT_LIBVLC
    const QFileInfo file(path);
    if (!available() || (state() != State::Playing && state() != State::Paused) ||
        !file.isAbsolute() || !file.isFile() || file.isSymLink() || !file.isReadable() ||
        file.size() <= 0 || file.size() > 2 * 1024 * 1024 ||
        file.suffix().compare("srt", Qt::CaseInsensitive) != 0) return false;
    const auto canonical = file.canonicalFilePath();
    if (canonical.isEmpty()) return false;
    const auto uri = QUrl::fromLocalFile(canonical).toEncoded();
    return libvlc_media_player_add_slave(backend->player, libvlc_media_slave_type_subtitle, uri.constData(), true) == 0;
#else
    Q_UNUSED(path);
    return false;
#endif
}
