#include "localplayer.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if (args.value(1)=="-loglevel") {
        if (args.size()!=8 || args.value(4)!="-protocol_whitelist" || args.value(5)!="file" ||
            args.value(6)!="-i") return 1;
        const auto path=args.last();
        if (path.endsWith("bad.mp4")) { std::cerr<<"fixture error\n"; return 0; }
        if (path.endsWith("long.wav")) QThread::sleep(8);
        return QFile::exists(path) ? 0 : 1;
    }
    QTemporaryDir temp;
    if (!temp.isValid() || !QFile::copy(app.applicationFilePath(),temp.filePath("ffplay"))) return 1;
    qputenv("PATH",temp.path().toUtf8());
    const auto make=[&](const QString &name) {
        QFile file(temp.filePath(name));
        if (file.open(QIODevice::WriteOnly)) file.write("fixture");
        file.close();
        return inspectLocalMedia(file.fileName());
    };
    LocalPlayer player;
    QString status;
    bool launched=false;
    QObject::connect(&player,&LocalPlayer::status,&app,[&](const QString &text,bool) {
        status=text;
        launched |= text.contains("Playing");
    });
    const auto wait=[&](auto wanted) {
        QElapsedTimer clock;
        clock.start();
        while (!wanted() && clock.elapsed()<2500) { app.processEvents(); QThread::msleep(5); }
        return wanted();
    };
    int failures=0;
    const auto check=[&](bool result,const char *text) {
        std::cout<<(result?"PASS ":"FAIL ")<<text<<'\n';
        failures+=!result;
    };
    auto named=make("- Café option-like.wav");
    check(player.play(named) && wait([&]{return status=="Playback finished." || status.contains("error");}) &&
          status=="Playback finished." && launched,"child receives Unicode path as one argument");
    check(player.play(make("bad.mp4")) && wait([&]{return status.contains("error");}),
          "child stderr produces redacted playback failure");
    launched=false;
    check(player.play(make("long.wav")) && wait([&]{return launched;}) && player.busy(),"supervised long child starts");
    player.stop();
    check(wait([&]{return !player.busy();}) && status=="Playback stopped.","stop terminates the child");
    QFile::remove(named.path);
    check(!player.play(named),"missing files are rejected before launch");
    return failures?1:0;
}
