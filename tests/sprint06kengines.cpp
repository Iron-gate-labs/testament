#include "mediaprobe.h"
#include "modemtransfer.h"
#include "recoveryjob.h"
#ifdef TESTAMENT_SWORD_PROBE
#include "swordadapter.h"
#endif
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QtEndian>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <iostream>

namespace {
void check(bool ok, const char *what) {
    if (ok) { std::cout << "PASS " << what << std::endl; return; }
    std::cerr << "FAIL " << what << std::endl;
    std::exit(1);
}
bool put(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(data) == data.size();
}
QByteArray get(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
bool command(const QString &cwd, const QString &program, const QStringList &arguments) {
    QProcess cmd;
    cmd.setWorkingDirectory(cwd);
    cmd.start(program, arguments);
    if (!cmd.waitForFinished(10000)) { cmd.kill(); cmd.waitForFinished(1000); return false; }
    if (cmd.exitCode()) std::cerr << cmd.readAllStandardError().constData() << std::endl;
    return cmd.exitCode() == 0 && cmd.exitStatus() == QProcess::NormalExit;
}
template<class F> bool until(F complete, int limit=15000) {
    QElapsedTimer timer; timer.start();
    while (timer.elapsed() < limit) {
        QCoreApplication::processEvents();
        if (complete()) return true;
        QThread::msleep(5);
    }
    return false;
}
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir scratch;
    check(scratch.isValid(), "isolated fixture");
    const auto root = scratch.path();
    check(QDir(root).mkdir("media"), "media fixture directory");
    const auto wav = root + "/media/tone.wav";
    check(command(root, "ffmpeg", {"-v","error","-f","lavfi","-i","sine=frequency=500:duration=0.25","-c:a","pcm_s16le",wav}),
        "generate WAV");
    MediaProbe media;
    bool info = false;
    QString mediaText, mediaError;
    QObject::connect(&media,&MediaProbe::finished,[&](const QString &text,const QString &error){
        info = true; mediaText = text; mediaError = error;
    });
    check(media.start(wav) && until([&]{return info;}) && mediaError.isEmpty() &&
          mediaText.contains("pcm_s16le") && mediaText.contains("Duration"), "bounded media metadata");
    const auto bad = root + "/media/bad.mp4";
    put(bad, "malformed");
    info = false;
    check(media.start(bad) && until([&]{return info;}) && !mediaError.isEmpty(), "malformed media rejected");

    QDir(root).mkdir("par");
    const auto par = root + "/par";
    const auto payload = par + "/payload.bin";
    QByteArray original;
    for (int i=0; i<65536; ++i) original.append(char((i * 131 + i / 17) % 253));
    check(put(payload, original) && command(par, "par2", {"c","-t2","-T1","-m32","-s4096","-c4","payload.par2","payload.bin"}), "recovery fixture");
    const auto archive = par + "/payload.par2";
    std::atomic_bool cancel = false;
    auto healthy = runRecovery(archive, root + "/stage", false, cancel);
    std::cout << healthy.status.toStdString() << ' ' << healthy.exitCode << std::endl;
    check(healthy.exitCode == 0, "healthy recovery set");
    auto damaged = original;
    damaged.fill('\0', 4096);
    damaged += original.mid(4096);
    check(put(payload, damaged), "damaged fixture");
    check(runRecovery(archive, root + "/stage", false, cancel).exitCode == 1, "repairable damage");
    auto repaired = runRecovery(archive, root + "/stage", true, cancel);
    check(repaired.exitCode == 0 && !repaired.staged.isEmpty() &&
        get(repaired.staged + "/payload.bin") == original && get(payload) == damaged, "separate repair preserves source");
    check(QFile::remove(payload) && runRecovery(archive, root + "/stage", true, cancel).exitCode == 2 &&
        !QFile::exists(payload), "missing unrecoverable payload preserved");
    check(put(par + "/bad.par2", "invalid") && runRecovery(par + "/bad.par2", root + "/stage", false, cancel).exitCode == -1,
          "malformed recovery packet rejected");
    auto hostile = get(archive);
    for (qsizetype offset = 0; offset < hostile.size();) {
        const auto length = qFromLittleEndian<quint64>(hostile.constData() + offset + 8);
        if (hostile.mid(offset + 56, 8) == "FileDesc") {
            hostile.replace(offset + 120, 11, "../safe.bin");
            hostile.replace(offset + 16, 16, QCryptographicHash::hash(hostile.mid(offset + 32, length - 32), QCryptographicHash::Md5));
            break;
        }
        offset += length;
    }
    check(put(par + "/unsafe.par2", hostile) &&
        runRecovery(par + "/unsafe.par2", root + "/stage", true, cancel).status.contains("unsafe"),
        "valid-digest path traversal packet rejected before subprocess");


    for (const auto &protocol : {QString("XMODEM"),QString("YMODEM"),QString("ZMODEM")}) {
        const auto sendPath = root + "/local.bin";
        check(put(sendPath, original), "binary send fixture");
        const auto stage = root + '/' + protocol;
        check(QDir().mkdir(stage), "modem staging directory");
        ModemTransfer sender, receiver;
        QObject::connect(&sender,&ModemTransfer::transmit,&receiver,&ModemTransfer::receive);
        QObject::connect(&receiver,&ModemTransfer::transmit,&sender,&ModemTransfer::receive);
        bool sent = false, received = false, sentOK = false, receivedOK = false;
        QObject::connect(&sender,&ModemTransfer::finished,[&](bool ok, const QString &msg){
            sent=true;sentOK=ok; std::cout << msg.toStdString() << std::endl;
        });
        QObject::connect(&receiver,&ModemTransfer::finished,[&](bool ok, const QString &msg){
            received=true;receivedOK=ok; std::cout << msg.toStdString() << std::endl;
        });
        const auto destination = protocol == "XMODEM" ? stage + "/local.bin" : stage;
        check(receiver.start(protocol,true,destination) && sender.start(protocol,false,sendPath), "modem endpoints start");
        check(until([&]{return sent && received;}) && sentOK && receivedOK && get(stage+"/local.bin")==original,
              qPrintable(protocol + " payload and shutdown"));
        const auto cancelDir = stage + "-cancel";
        check(QDir().mkdir(cancelDir), "separate cancelled receive staging");
        ModemTransfer blocked;
        bool closed = false;
        QObject::connect(&blocked, &ModemTransfer::finished, [&](bool ok, const QString &message) {
            closed = !ok && message.contains("cancelled");
        });
        check(blocked.start(protocol,true,protocol == "XMODEM" ? cancelDir + "/cancel.bin" : cancelDir),
              "start cancellable receiver");
        QTimer::singleShot(120, &blocked, &ModemTransfer::cancel);
        check(until([&]{return closed && !blocked.active();}, 4000),
              qPrintable(protocol + " cancellation reaps subprocess"));

    }
#ifdef TESTAMENT_SWORD_PROBE
    if (app.arguments().size() == 2) {
        const auto moduleRoot = app.arguments().at(1);
        const auto list = inspectSword(moduleRoot);
        check(list.error.isEmpty() && list.modules.contains("JCFixture"), "SWORD discovery");
        const auto text = inspectSword(moduleRoot, "JCFixture", "Gen.1.1");
        if (!text.error.isEmpty()) std::cout << text.error.toStdString() << std::endl;
        check(text.error.isEmpty() && text.text.contains(QString::fromUtf8("Fixture café שלום")), "SWORD exact UTF-8");
        check(!inspectSword(moduleRoot,"JCFixture","Gen.1.999").error.isEmpty(), "SWORD verse out of range");
        const auto result = searchSword(moduleRoot, "JCFixture", "chapter");
        std::cout << result.error.toStdString() << " " << result.text.toStdString() << std::endl;
        check(result.error.isEmpty() && result.text.contains("Genesis 2:1"), "private index lookup");
        bool activeIndexObserved = false;
        const auto cancelled = searchSword(moduleRoot, "JCFixture", "chapter", [&](int percent) {
            if (percent > 0 && percent < 100) activeIndexObserved = true;
            return !activeIndexObserved;
        });
        check(activeIndexObserved && cancelled.error == "Search cancelled." && cancelled.text.isEmpty(),
              "active SWORD progress observed and cancelled result discarded");
        const auto replay = searchSword(moduleRoot, "JCFixture", "chapter");
        check(replay.error.isEmpty() && replay.text.contains("Genesis 2:1"),
              "fresh private index works after cancellation");
    }
#endif
}
