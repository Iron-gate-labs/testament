#include "torrentjob.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <libtorrent/session.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/torrent_info.hpp>
#include <iostream>

namespace lt = libtorrent;
namespace {
void require(bool condition, const char *label) {
    std::cout << (condition ? "PASS " : "FAIL ") << label << std::endl;
    if (!condition) std::exit(1);
}
template<class F> bool wait(F predicate, int timeout = 25000) {
    QElapsedTimer timer; timer.start();
    do {
        QCoreApplication::processEvents();
        if (predicate()) return true;
        QThread::msleep(15);
    } while (timer.elapsed() < timeout);
    return false;
}
QByteArray read(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
}
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 5 && args.at(1) == "--pause-for-crash") {
        TorrentJob child;
        require(child.load(read(args.at(2))), "child imports qualified fixture");
        bool paused = false;
        qint64 bytes = 0;
        QObject::connect(&child, &TorrentJob::updated, [&](const QString &, int percent, qint64 down, qint64, int, int) {
            if (paused || down < 128 * 1024 || percent >= 100) return;
            bytes = down;
            paused = true;
            child.pause(true);
        });
        require(child.start(args.at(3), {0}, args.at(4).toInt()), "child authorized transfer");
        require(wait([&]{return paused && QFile::exists(args.at(3) + "/.testament-resume");}, 10000),
                "child paused with a saved partial checkpoint");
        std::cout << "CRASH_READY " << bytes << std::endl;
        return app.exec();
    }
    require(argc == 2, "qualified fixture path");
    const QString fixture = QString::fromLocal8Bit(argv[1]);
    const auto bytes = read(fixture + "/fixture.torrent");
    auto magnet = QString::fromUtf8(read(fixture + "/fixture.magnet")).trimmed();
    QTemporaryDir scratch;
    require(scratch.isValid(), "isolated transfer folder");
    const auto stage = scratch.path() + "/stage";
    const auto seeds = scratch.path() + "/seed";
    require(QDir().mkpath(seeds + "/payload") && QDir().mkdir(stage), "independent transfer staging");
    for (const auto &name : {"alpha.bin", "beta.bin"})
        require(QFile::copy(fixture + "/seed/payload/" + name, seeds + "/payload/" + name), "copy seed fixture");

    TorrentJob job;
    require(!job.load("not-bencoded"), "malformed torrent rejected");
    require(!job.load(read(fixture + "/rejected-path.torrent")), "raw unsafe path rejected");
    require(job.inspectMagnet(magnet) && job.files().isEmpty(), "magnet parsed without start");
    const auto hash = job.fingerprint();
    require(job.load(bytes) && job.files().size() == 2 && job.fingerprint() == hash && !job.active(), "bounded local import and identity");
    require(QFile::link(seeds + "/payload/alpha.bin", stage + "/escape") &&
            !job.start(stage,{0},6881) && QFile::remove(stage + "/escape"), "staging rejects symbolic links");

    lt::settings_pack settings;
    settings.set_str(lt::settings_pack::listen_interfaces,"127.0.0.1:0");
    settings.set_str(lt::settings_pack::outgoing_interfaces,"127.0.0.1");
    settings.set_bool(lt::settings_pack::enable_dht,false);
    settings.set_bool(lt::settings_pack::enable_lsd,false);
    settings.set_bool(lt::settings_pack::enable_upnp,false);
    settings.set_bool(lt::settings_pack::enable_natpmp,false);
    // Both fixture peers share the loopback IP and use independent sessions.
    settings.set_bool(lt::settings_pack::allow_multiple_connections_per_ip, true);
    lt::session seeder(settings);
    lt::error_code error;
    lt::add_torrent_params params;
    params.save_path = seeds.toStdString();
    params.ti = std::make_shared<lt::torrent_info>(lt::span<char const>(bytes.constData(), bytes.size()),error,lt::from_span);
    require(!error,"seeder metadata");
    params.flags &= ~(lt::torrent_flags::auto_managed | lt::torrent_flags::paused);
    params.flags |= lt::torrent_flags::disable_pex | lt::torrent_flags::disable_dht | lt::torrent_flags::disable_lsd;
    auto upstream = seeder.add_torrent(std::move(params), error);
    require(!error && wait([&]{return upstream.status().is_seeding && seeder.listen_port();}),"loopback seeder");
    upstream.set_upload_limit(1024 * 1024);
    TorrentJob metadataOnly;
    bool magnetReady = false;
    QObject::connect(&metadataOnly, &TorrentJob::metadataAvailable, [&](const QByteArray &bytes) {
        magnetReady = !bytes.isEmpty();
    });
    require(metadataOnly.inspectMagnet(magnet) && metadataOnly.fetchMetadata(seeder.listen_port()),
            "authorize metadata-only loopback fetch");
    require(wait([&]{return magnetReady;},18000) && !metadataOnly.active() &&
            metadataOnly.fingerprint() == hash && metadataOnly.files().size() == 2,
            "candidate receives and validates magnet metadata, then awaits separate Start");
    QString state;
    qint64 received = 0;
    QObject::connect(&job, &TorrentJob::updated, [&](const QString &s,int,qint64 down,qint64,int,int) {
        if (state != s) std::cout << s.toStdString() << std::endl;
        state=s; received=down;
    });
    require(job.start(stage,{0},seeder.listen_port()),"explicit selected transfer start");
    require(wait([&]{return received > 0 && job.active();}),"active progress");
    job.pause(true);
    require(wait([&]{return state == "Paused";},5000),"pause");
    job.pause(false);
    require(wait([&]{return !job.active();}) && state.startsWith("Completed"),"resume verified selected completion");
    require(read(stage + "/payload/alpha.bin") == read(seeds + "/payload/alpha.bin") &&
            !QFile::exists(stage + "/payload/beta.bin"),"selected file matches, omitted file absent");
    require(QFile::exists(stage + "/.testament-resume"),"completed piece checkpoint persisted");
    {
        QTemporaryDir leftStage, rightStage;
        TorrentJob left, right;
        require(leftStage.isValid() && rightStage.isValid() && left.load(bytes) && right.load(bytes),
                "prepare two independent loopback torrent jobs");
        QString leftState, rightState;
        QObject::connect(&left, &TorrentJob::updated, [&](const QString &value, int, qint64, qint64, int, int) {
            leftState = value;
        });
        QObject::connect(&right, &TorrentJob::updated, [&](const QString &value, int, qint64, qint64, int, int) {
            rightState = value;
        });
        require(left.start(leftStage.path(), {0}, seeder.listen_port()) &&
                right.start(rightStage.path(), {1}, seeder.listen_port()) &&
                left.active() && right.active(), "two explicitly started torrent jobs are simultaneously active");
        const bool finished = wait([&]{ return !left.active() && !right.active(); }, 18000);
        std::cout << "Parallel fixture states: " << leftState.toStdString() << " | " << rightState.toStdString() << std::endl;
        require(finished && leftState.startsWith("Completed") && rightState.startsWith("Completed"),
                "both simultaneous loopback torrent jobs complete");
        require(read(leftStage.filePath("payload/alpha.bin")) == read(seeds + "/payload/alpha.bin") &&
                !QFile::exists(leftStage.filePath("payload/beta.bin")) &&
                read(rightStage.filePath("payload/beta.bin")) == read(seeds + "/payload/beta.bin") &&
                !QFile::exists(rightStage.filePath("payload/alpha.bin")),
                "simultaneous jobs retain independent selections and exact payloads");
    }
    TorrentJob restored;
    require(restored.load(bytes),"new job reconstructs torrent metadata");
    QString restoredState;
    qint64 restoredBytes = -1;
    QObject::connect(&restored, &TorrentJob::updated, [&](const QString &s,int,qint64 down,qint64,int,int) {
        restoredState = s; restoredBytes = down;
    });
    require(restored.start(stage,{0},seeder.listen_port()) && restoredState == "Loaded durable resume data" &&
            wait([&]{return !restored.active();}) && restoredState.startsWith("Completed") && restoredBytes == 0,
            "fresh job loads checkpoint and completes without fetching payload again");
    QFile broken(stage + "/.testament-resume");
    require(broken.open(QIODevice::WriteOnly | QIODevice::Truncate) && broken.write("partial") == 7,
            "simulate interrupted checkpoint data");
    broken.close();
    require(restored.start(stage,{0},seeder.listen_port()) && restoredState == "Checking staged pieces" &&
            wait([&]{return !restored.active();}) && restoredState.startsWith("Completed") && restoredBytes == 0,
            "corrupt checkpoint falls back to checking existing files");
    QFile corrupted(stage + "/payload/alpha.bin");
    require(corrupted.open(QIODevice::ReadWrite) && corrupted.write(QByteArray(16384, '\0')) == 16384,
            "introduce synthetic piece corruption");
    corrupted.close();
    require(job.start(stage,{0},seeder.listen_port()) &&
            wait([&]{return !job.active();}) && state.startsWith("Completed") &&
            read(stage + "/payload/alpha.bin") == read(seeds + "/payload/alpha.bin"),
            "restart piece verification repairs staged corruption");
    require(job.start(stage,{0},seeder.listen_port(),true) &&
            wait([&]{return state.contains("authorized seeding active");}) && job.active(),
            "explicit one-run permission keeps completed job active");
    job.cancel();
    require(!job.active(),"cancel stops authorized seeding");

    QTemporaryDir cancelled;
    require(job.start(cancelled.path(),{0,1},seeder.listen_port()) &&
            wait([&]{return received > 0 && job.active();}),"start cancellable transfer");
    job.cancel();
    require(!job.active() && state.startsWith("Cancelled"),"cancel active transfer and stop sharing");
    QTemporaryDir interrupted;
    require(interrupted.isValid(), "isolated crash staging");
    QProcess child;
    child.setProcessChannelMode(QProcess::MergedChannels);
    child.start(app.applicationFilePath(), {"--pause-for-crash", fixture + "/fixture.torrent",
        interrupted.path(), QString::number(seeder.listen_port())});
    QByteArray evidence;
    const bool ready = wait([&] {
        evidence += child.readAll();
        return evidence.contains("CRASH_READY ") || child.state() == QProcess::NotRunning;
    }, 12000) && evidence.contains("CRASH_READY ");
    child.kill();
    const bool exited = child.state() == QProcess::NotRunning || child.waitForFinished(2500);
    std::cout << evidence.constData();
    require(ready && exited && child.exitStatus() == QProcess::CrashExit,
            "unexpected child exit leaves a paused partial checkpoint");
    TorrentJob recovered;
    require(recovered.load(bytes) && !recovered.active(), "reconstructing a job alone does not start networking");
    QString crashState;
    qint64 fetched = -1;
    QObject::connect(&recovered, &TorrentJob::updated, [&](const QString &s,int,qint64 down,qint64,int,int) {
        crashState = s;
        fetched = down;
    });
    const bool restarted = recovered.start(interrupted.path(), {0}, seeder.listen_port());
    std::cout << "Crash restart initial state: " << crashState.toStdString()
              << " error: " << recovered.error().toStdString() << std::endl;
    const bool reused = crashState == "Loaded durable resume data";
    const bool completed = restarted && wait([&]{return !recovered.active();}, 12000);
    std::cout << "Crash restart final state: " << crashState.toStdString()
              << " received bytes: " << fetched << " payload bytes: " << recovered.files().first().size << std::endl;
    require(completed && reused && crashState.startsWith("Completed") && fetched > 0 &&
            fetched < recovered.files().first().size &&
            read(interrupted.path() + "/payload/alpha.bin") == read(seeds + "/payload/alpha.bin"),
            "restart reuses completed pieces and downloads only the missing payload");
    seeder.remove_torrent(upstream);
}
