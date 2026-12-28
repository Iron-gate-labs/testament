#include "localplayer.h"
#include <QStandardPaths>
#include <QTimer>

LocalPlayer::LocalPlayer(QObject *parent) : QObject(parent) {
    process.setStandardOutputFile(QProcess::nullDevice());
    connect(&process,&QProcess::readyReadStandardError,this,[this] {
        reportsError |= !process.readAllStandardError().isEmpty();
    });
    connect(&process,&QProcess::started,this,[this] { emit status("Playing in external FFplay",true); });
    connect(&process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error) {
        if (error==QProcess::FailedToStart) emit status("FFplay could not start.",false);
    });
    connect(&process,&QProcess::finished,this,[this](int code,QProcess::ExitStatus exit) {
        reportsError |= !process.readAllStandardError().isEmpty();
        emit status(stopping ? "Playback stopped." : reportsError || code || exit==QProcess::CrashExit
                     ? "FFplay reported a playback error." : "Playback finished.",false);
    });
}

LocalPlayer::~LocalPlayer() {
    disconnect(&process,nullptr,this,nullptr);
    if (busy()) { process.kill(); process.waitForFinished(1000); }
}

bool LocalPlayer::play(const LocalMedia &media) {
    if (busy()) return false;
    const auto executable=QStandardPaths::findExecutable("ffplay");
    const auto args=localPlaybackArguments(media);
    if (executable.isEmpty() || args.isEmpty()) return false;
    reportsError=stopping=false;
    process.start(executable,QStringList{"-loglevel","error"}+args,QIODevice::ReadOnly);
    emit status("Starting external FFplay…",true);
    return true;
}

void LocalPlayer::stop() {
    if (!busy() || stopping) return;
    stopping=true;
    process.terminate();
    QTimer::singleShot(1000,this,[this]{ if (stopping && busy()) process.kill(); });
}
