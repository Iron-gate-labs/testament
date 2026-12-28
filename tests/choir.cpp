#include "mediaplayer.h"
#include "feedreader.h"
#include "transferqueue.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>

int main(int argc,char **argv)
{
    QCoreApplication app(argc,argv);
    QTemporaryDir root;
    MediaPlayer player(nullptr,true);
    if (!player.available()) return 77;
    const auto wait=[&](auto condition,int timeout=3000) {
        QElapsedTimer timer;
        timer.start();
        while (!condition() && timer.elapsed()<timeout) {
            app.processEvents();
            QThread::msleep(10);
        }
        return condition();
    };
    using State=MediaPlayer::State;
    if (argc==2 && QString::fromLocal8Bit(argv[1])=="--reviewed-genesis") {
        TransferQueue queue(root.filePath("stage"));
        const QUrl url("https://ebible.org/engwebu/mp3/02_GEN_01.mp3");
        const auto id=queue.addUrl(url,"cd4d21801e90c680331146cdb91a944efdaaa5c852d4e210879c274dde3a86cc",false,5266900);
        if (id.isEmpty() || queue.activeCount() || !queue.start(id) ||
            !wait([&]{return !queue.activeCount();},25000)) return 10;
        const auto path=queue.verifiedPath(id);
        const auto media=inspectLocalMedia(path);
        if (path.isEmpty() || !player.open(media) ||
            !wait([&]{return player.state()==State::Playing && player.duration()>0;})) return 11;
        std::cout<<"Reviewed Genesis 1 received via shared HTTPS queue and decoded. Duration "<<player.duration()<<" ms\n";
        player.stop();
        return 0;
    }
    if (argc==3 && QString::fromLocal8Bit(argv[1])=="--synthetic-video") {
        const auto media=inspectLocalMedia(QString::fromLocal8Bit(argv[2]));
        if (!player.open(media) || !wait([&]{return player.state()==State::Playing;}) ||
            !wait([&]{return player.state()==State::Finished;},5000)) return 13;
        std::cout<<"Synthetic Ogg Theora video played to completion using the dummy video output.\n";
        return 0;
    }
    QList<QPair<QString,QUrl>> feeds;
    if (!parsePodcastOpml("<opml><body><outline text='Example' xmlUrl='https://example.invalid/podcast'/></body></opml>",feeds) ||
        feeds.size()!=1 || !parsePodcastOpml(encodePodcastOpml(feeds),feeds) || feeds.size()!=1 ||
        parsePodcastOpml("<!DOCTYPE opml [<!ENTITY e SYSTEM 'file:///tmp/private'>]><opml><body>&e;</body></opml>",feeds) ||
        parsePodcastOpml("<opml><body><outline xmlUrl='https://user:secret@example.invalid/rss'/></body></opml>",feeds))
        return 12;
    QFile fixture(root.filePath("synthetic tone.wav"));
    if (!fixture.open(QIODevice::WriteOnly)) return 1;
    QDataStream io(&fixture);
    io.setByteOrder(QDataStream::LittleEndian);
    constexpr quint32 samples=48000, bytes=samples*2;
    io.writeRawData("RIFF",4);
    io << quint32(36+bytes);
    io.writeRawData("WAVEfmt ",8);
    io << quint32(16) << quint16(1) << quint16(1) << quint32(16000) << quint32(32000)
       << quint16(2) << quint16(16);
    io.writeRawData("data",4);
    io << bytes;
    for (quint32 i=0;i<samples;++i) io << qint16(i%40<20 ? 1800 : -1800);
    fixture.close();
    const auto item=inspectLocalMedia(fixture.fileName());
    QElapsedTimer startup;
    startup.start();
    if (!player.open(item) || !wait([&]{return player.state()==State::Playing && player.duration()>0;})) return 2;
    std::cout<<"Synthetic WAV playback startup "<<startup.elapsed()<<" ms\n";
    player.pause(true);
    if (!wait([&]{return player.state()==State::Paused;})) return 3;
    if (!player.seekable()) return 4;
    player.seek(1900);
    player.volume(30);
    player.mute(true);
    player.pause(false);
    if (!wait([&]{return player.position()>=1700;})) return 5;
    if (!wait([&]{return player.state()==State::Finished;})) return 6;
    player.stop();
    if (player.state()!=State::Stopped || player.open({})) return 7;
    QFile invalid(root.filePath("invalid.wav"));
    if (!invalid.open(QIODevice::WriteOnly)) return 8;
    invalid.write("invalid media");
    invalid.close();
    if (!player.open(inspectLocalMedia(invalid.fileName())) ||
        !wait([&]{return player.state()==State::Error || player.state()==State::Finished;})) return 9;
    return 0;
}
