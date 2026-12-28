#include "torrentjob.h"
#include <QDir>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QFile>
#include <sys/stat.h>
#include <libtorrent/alert_types.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/write_resume_data.hpp>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QFileInfo>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <filesystem>
#include <libtorrent/bdecode.hpp>
#include <libtorrent/ip_filter.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/address.hpp>

namespace lt = libtorrent;
namespace {
constexpr qsizetype resumeLimit = 2 * 1024 * 1024;

constexpr auto stageGuardName = ".testament-torrent.guard";

std::unique_ptr<QFile> lockStage(const QString &stage) {
    const auto path = QFile::encodeName(QDir(stage).filePath(stageGuardName));
    const int fd = open(path.constData(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return {};
    struct stat identity{};
    auto lock = std::make_unique<QFile>();
    if (fstat(fd, &identity) != 0 || !S_ISREG(identity.st_mode) ||
        identity.st_nlink != 1 || identity.st_uid != geteuid() ||
        flock(fd, LOCK_EX | LOCK_NB) != 0 ||
        !lock->open(fd, QIODevice::ReadWrite, QFileDevice::AutoCloseHandle)) {
        close(fd);
        return {};
    }
    return lock;
}

QByteArray fileIdentity(const QString &stage, const QList<TorrentFile> &files, const QString &fingerprint) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QStringList paths;
    for (const auto &file : files) paths << file.name;
    paths << '.' + fingerprint + ".parts";
    for (const auto &path : paths) {
        struct stat info{};
        const auto full = QFile::encodeName(QDir(stage).filePath(path));
        if (lstat(full.constData(), &info) != 0) {
            if (errno != ENOENT) return {};
            hash.addData(QByteArrayLiteral("missing\n"));
            continue;
        }
        if (!S_ISREG(info.st_mode) || info.st_nlink != 1) return {};
        const auto identity = QString("%1:%2:%3:%4:%5\n")
            .arg(qulonglong(info.st_dev)).arg(qulonglong(info.st_ino)).arg(qlonglong(info.st_size))
            .arg(qlonglong(info.st_ctim.tv_sec)).arg(qlonglong(info.st_ctim.tv_nsec));
        hash.addData(identity.toLatin1());
    }
    return hash.result();
}

QString resumePath(const QString &stage) {
    return QDir(stage).filePath(".testament-resume");
}

bool restorePieces(lt::add_torrent_params &params, const QString &stage, const QByteArray &identity) {
    if (identity.isEmpty()) return false;
    QFile saved(resumePath(stage));
    if (!saved.open(QIODevice::ReadOnly)) return false;
    const auto envelope = saved.read(resumeLimit + 1);
    if (envelope.size() <= 64 || envelope.size() > resumeLimit || envelope.first(32) != identity) return false;
    const auto payload = envelope.sliced(64);
    if (envelope.sliced(32, 32) != QCryptographicHash::hash(payload, QCryptographicHash::Sha256)) return false;
    lt::error_code error;
    auto decoded = lt::read_resume_data(lt::span<char const>(payload.constData(), payload.size()), error);
    if (error || decoded.info_hashes != params.ti->info_hashes() ||
        decoded.have_pieces.size() != params.ti->num_pieces() || decoded.have_pieces.none_set()) return false;
    // Rebuild all paths, limits, priorities and network settings from the live authorized job.
    params.have_pieces = std::move(decoded.have_pieces);
    return true;
}

bool canonicalComponent(lt::string_view value) {
    if (value.empty() || value.size() > 128 || value.back() == '.' || value.back() == ' ') return false;
    static const QRegularExpression allowed("^[A-Za-z0-9][A-Za-z0-9_. -]*$");
    return allowed.match(QString::fromLatin1(value.data(), value.size())).hasMatch();
}
bool validPath(const QString &path) {
    const auto names = path.split('/');
    if (names.size() > 16 || path.size() > 512) return false;
    for (const auto &name : names) {
        const auto bytes = name.toUtf8();
        if (!canonicalComponent({bytes.data(), size_t(bytes.size())})) return false;
    }
    return true;
}
bool checkedMetadata(const lt::bdecode_node &root) {
    for (const auto key : {"announce", "announce-list", "url-list", "httpseeds", "nodes"})
        if (root.dict_find(key)) return false;
    const auto info = root.dict_find_dict("info");
    if (!info || info.dict_find("meta version") || info.dict_find("name.utf-8")
        || !canonicalComponent(info.dict_find_string_value("name")) || info.dict_find("attr"))
        return false;
    const auto files = info.dict_find_list("files");
    if (!files) return bool(info.dict_find_int("length"));
    if (!files.list_size() || files.list_size() > 500) return false;
    QSet<QString> paths, directories;
    for (int i = 0; i < files.list_size(); ++i) {
        const auto item = files.list_at(i);
        if (item.type() != lt::bdecode_node::dict_t || item.dict_find("path.utf-8") || item.dict_find("attr"))
            return false;
        const auto pathsNode = item.dict_find_list("path");
        if (!pathsNode || pathsNode.list_size() == 0 || pathsNode.list_size() > 15 || !item.dict_find_int("length"))
            return false;
        QString name;
        for (int j = 0; j < pathsNode.list_size(); ++j) {
            const auto node = pathsNode.list_at(j);
            if (node.type() != lt::bdecode_node::string_t || !canonicalComponent(node.string_value())) return false;
            if (!name.isEmpty()) name += '/';
            name += QString::fromLatin1(node.string_ptr(), node.string_length()).toCaseFolded();
            if (paths.contains(name)) return false;
            if (j + 1 != pathsNode.list_size()) directories.insert(name);
        }
        if (directories.contains(name)) return false;
        paths.insert(name);
    }
    return true;
}
}
struct TorrentJob::Impl {
    std::shared_ptr<lt::torrent_info> metadata;
    std::unique_ptr<QTemporaryDir> metadataScratch;
    std::unique_ptr<QFile> stageLock;
    lt::info_hash_t pendingHash;
    QElapsedTimer metadataDeadline;
    bool fetching = false;
    bool allowSeeding = false;
    bool resumePending = false;
    bool finishing = false;
    bool finalCheckpoint = false;
    QElapsedTimer checkpointClock;
    QByteArray checkpointIdentity;
    QString stage;
    std::unique_ptr<lt::session> session;
    lt::torrent_handle handle;
    QTimer poll;
    QList<TorrentFile> files;
    QString fingerprint, error;
};
TorrentJob::TorrentJob(QObject *parent) : QObject(parent), impl(std::make_unique<Impl>()) {
    impl->poll.setInterval(350);
    connect(&impl->poll, &QTimer::timeout, this, &TorrentJob::tick);
}
TorrentJob::~TorrentJob() {
    if (active()) impl->session->remove_torrent(impl->handle);
}
bool TorrentJob::load(const QByteArray &bytes) {
    if (active()) return false;
    impl->metadata.reset();
    impl->pendingHash = {};
    impl->files.clear();
    impl->fingerprint.clear();
    impl->error = tr("Invalid, unsupported or unsafe torrent metadata.");
    if (bytes.isEmpty() || bytes.size() > 1024 * 1024) return false;
    lt::error_code error;
    const lt::span<char const> input(bytes.constData(), bytes.size());
    const auto node = lt::bdecode(input, error, nullptr, 24, 12000);
    if (error || !checkedMetadata(node)) return false;
    auto torrent = std::make_shared<lt::torrent_info>(input, error, lt::from_span);
    if (error || torrent->total_size() <= 0 || torrent->total_size() > 4LL * 1024 * 1024 * 1024) return false;
    QList<TorrentFile> files;
    for (auto index : torrent->files().file_range()) {
        const auto path = QString::fromStdString(torrent->files().file_path(index));
        if (!validPath(path)) return false;
        files << TorrentFile{path, torrent->files().file_size(index)};
    }
    impl->files = files;
    impl->fingerprint = QString::fromLatin1(QByteArray::fromStdString(torrent->info_hashes().v1.to_string()).toHex());
    impl->metadata = std::move(torrent);
    impl->error.clear();
    return true;
}
bool TorrentJob::inspectMagnet(const QString &magnet) {
    if (active() || magnet.size() > 4096 || !magnet.startsWith("magnet:?")) return false;
    lt::error_code error;
    auto parsed = lt::parse_magnet_uri(magnet.toStdString(), error);
    if (error || !parsed.info_hashes.has_v1()) return false;
    impl->files.clear();
    impl->metadata.reset();
    impl->pendingHash = lt::info_hash_t(parsed.info_hashes.v1);
    impl->fingerprint = QString::fromLatin1(QByteArray::fromStdString(parsed.info_hashes.v1.to_string()).toHex());
    impl->error.clear();
    return true;
}
QList<TorrentFile> TorrentJob::files() const { return impl->files; }
QString TorrentJob::fingerprint() const { return impl->fingerprint; }
QString TorrentJob::error() const { return impl->error; }
bool TorrentJob::active() const { return impl->handle.is_valid(); }
void TorrentJob::prepareSession() {
    if (!impl->session) {
        lt::settings_pack settings;
        settings.set_int(lt::settings_pack::max_metadata_size, 1024 * 1024 - 8);
        settings.set_str(lt::settings_pack::listen_interfaces, "127.0.0.1:0");
        settings.set_str(lt::settings_pack::outgoing_interfaces, "127.0.0.1");
        for (const auto setting : {lt::settings_pack::enable_dht, lt::settings_pack::enable_lsd,
             lt::settings_pack::enable_upnp, lt::settings_pack::enable_natpmp})
            settings.set_bool(setting, false);
        auto session = std::make_unique<lt::session>(settings);
        lt::ip_filter filter;
        filter.add_rule(lt::make_address("0.0.0.0"), lt::make_address("255.255.255.255"), lt::ip_filter::blocked);
        filter.add_rule(lt::make_address("::"), lt::make_address("ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff"), lt::ip_filter::blocked);
        filter.add_rule(lt::make_address("127.0.0.1"), lt::make_address("127.0.0.1"), 0);
        session->set_ip_filter(filter);
        impl->session = std::move(session);
    }
}
bool TorrentJob::fetchMetadata(int peerPort) {
    impl->error = tr("Choose a supported magnet and a loopback peer.");
    if (active() || !impl->pendingHash.has_v1() || peerPort < 1 || peerPort > 65535) return false;
    if (!impl->metadataScratch) impl->metadataScratch = std::make_unique<QTemporaryDir>();
    if (!impl->metadataScratch->isValid()) return false;
    prepareSession();
    lt::add_torrent_params params;
    params.info_hashes = impl->pendingHash;
    params.save_path = impl->metadataScratch->path().toStdString();
    params.flags &= ~(lt::torrent_flags::auto_managed | lt::torrent_flags::paused);
    params.flags |= lt::torrent_flags::upload_mode | lt::torrent_flags::disable_pex |
        lt::torrent_flags::disable_lsd | lt::torrent_flags::disable_dht;
    lt::error_code error;
    impl->handle = impl->session->add_torrent(std::move(params), error);
    if (error || !active()) return false;
    impl->fetching = true;
    impl->metadataDeadline.start();
    impl->handle.connect_peer({lt::make_address("127.0.0.1"), static_cast<unsigned short>(peerPort)});
    impl->poll.start();
    emit updated(tr("Fetching metadata only"), 0, 0, 0, 0, 0);
    return true;
}
bool TorrentJob::start(const QString &stage, const QList<int> &selected, int peerPort, bool allowSeeding) {
    impl->error = tr("Select files and a loopback peer. Staging must contain only this torrent's regular files.");
    if (active() || !impl->metadata || selected.isEmpty() || peerPort < 1 || peerPort > 65535) return false;
    const QFileInfo directory(stage);
    if (!directory.isDir() || directory.canonicalFilePath() != QDir::cleanPath(directory.absoluteFilePath())) return false;
    const QFileInfo legacyLock(QDir(stage).filePath(".testament-torrent.lock"));
    if (legacyLock.exists() || legacyLock.isSymLink()) {
        impl->error = tr("Staging is locked by an earlier Testament version.");
        return false;
    }
    auto lock = lockStage(stage);
    if (!lock) {
        impl->error = tr("Staging is already in use.");
        return false;
    }
    QSet<QString> expected, parents;
    expected.insert(".testament-resume");
    expected.insert('.' + impl->fingerprint + ".parts");
    for (const auto &file : impl->files) {
        expected.insert(file.name);
        for (auto path = QFileInfo(file.name).path(); path != "."; path = QFileInfo(path).path()) parents.insert(path);
    }
    QDirIterator entries(stage, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        const auto path = entries.next();
        const auto relative = QDir(stage).relativeFilePath(path);
        const auto item = entries.fileInfo();
        if (relative == stageGuardName) continue;
        if (item.isSymLink() || (item.isDir() ? !parents.contains(relative) : !item.isFile() || !expected.contains(relative)))
            return false;
        if (item.isFile() && ([&] { std::error_code ec; return std::filesystem::hard_link_count(path.toStdString(), ec) != 1 || bool(ec); }())) return false;
    }
    std::vector<lt::download_priority_t> priorities(impl->files.size(), lt::dont_download);
    for (int index : selected) {
        if (index < 0 || index >= impl->files.size()) return false;
        priorities[index] = lt::default_priority;
    }
    prepareSession();
    lt::add_torrent_params params;
    params.ti = impl->metadata;
    params.save_path = stage.toStdString();
    params.file_priorities = std::move(priorities);
    const bool restored = restorePieces(params, stage, fileIdentity(stage, impl->files, impl->fingerprint));
    params.flags &= ~(lt::torrent_flags::auto_managed | lt::torrent_flags::paused);
    params.flags |= lt::torrent_flags::disable_pex | lt::torrent_flags::disable_lsd |
        lt::torrent_flags::disable_dht | lt::torrent_flags::override_trackers | lt::torrent_flags::override_web_seeds;
    lt::error_code error;
    impl->handle = impl->session->add_torrent(std::move(params), error);
    if (error || !active()) return false;
    impl->stageLock = std::move(lock);
    impl->allowSeeding = allowSeeding;
    impl->stage = stage;
    impl->resumePending = false;
    impl->finishing = false;
    impl->finalCheckpoint = false;
    impl->checkpointClock.start();
    impl->handle.set_upload_limit(256 * 1024);
    impl->handle.resume();
    impl->handle.connect_peer({lt::make_address("127.0.0.1"), static_cast<unsigned short>(peerPort)});
    impl->poll.start();
    impl->error.clear();
    emit updated(restored ? tr("Loaded durable resume data") : tr("Checking staged pieces"), 0, 0, 0, 0, 0);
    return true;
}
void TorrentJob::pause(bool paused) {
    if (!active()) return;
    if (paused) impl->handle.pause();
    else impl->handle.resume();
}
void TorrentJob::cancel() {
    if (!active()) return;
    impl->session->remove_torrent(impl->handle);
    impl->handle = {};
    impl->poll.stop();
    impl->fetching = false;
    impl->stageLock.reset();
    emit updated(tr("Cancelled • staged pieces retained"), 0, 0, 0, 0, 0);
}
void TorrentJob::tick() {
    if (!active()) return;
    const auto status = impl->handle.status();
    if (impl->fetching) {
        if (!status.has_metadata && !status.errc && impl->metadataDeadline.elapsed() < 15000) return;
        QByteArray bytes;
        if (const auto metadata = impl->handle.torrent_file(); status.has_metadata && metadata) {
            const auto raw = metadata->info_section();
            if (raw.size() > 0 && raw.size() <= 1024 * 1024 - 8)
                bytes = QByteArray("d4:info") + QByteArray(raw.data(), raw.size()) + "e";
        }
        impl->session->remove_torrent(impl->handle);
        impl->handle = {};
        impl->fetching = false;
        impl->poll.stop();
        if (bytes.isEmpty()) {
            emit updated(tr("Could not retrieve metadata from the loopback peer."), 0, 0, 0, 0, 0);
        } else if (load(bytes)) {
            emit metadataAvailable(bytes);
        } else {
            emit updated(tr("The peer supplied unsupported or unsafe metadata."), 0, 0, 0, 0, 0);
        }
        return;
    }

    bool checkpointDone = false;
    std::vector<lt::alert *> alerts;
    impl->session->pop_alerts(&alerts);
    for (const auto *alert : alerts) {
        const auto *saved = lt::alert_cast<lt::save_resume_data_alert>(alert);
        const auto *failed = lt::alert_cast<lt::save_resume_data_failed_alert>(alert);
        if ((saved && saved->handle == impl->handle) || (failed && failed->handle == impl->handle)) {
            impl->resumePending = false;
            checkpointDone = true;
        }
        if (!saved || saved->handle != impl->handle || impl->checkpointIdentity.isEmpty() ||
            saved->params.have_pieces.none_set() ||
            fileIdentity(impl->stage, impl->files, impl->fingerprint) != impl->checkpointIdentity) continue;
        const auto encoded = lt::write_resume_data_buf(saved->params);
        const QByteArray payload(encoded.data(), encoded.size());
        if (payload.size() + 64 > resumeLimit) continue;
        const auto envelope = impl->checkpointIdentity +
            QCryptographicHash::hash(payload, QCryptographicHash::Sha256) + payload;
        QSaveFile output(resumePath(impl->stage));
        if (output.open(QIODevice::WriteOnly)) {
            output.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
            if (output.write(envelope) == envelope.size()) output.commit();
        }
    }
    const bool completed = status.is_finished && !impl->allowSeeding;
    if (completed && !impl->finishing) {
        impl->finishing = true;
        impl->handle.pause();
        impl->checkpointClock.restart();
        checkpointDone = false;
    }
    if (!impl->resumePending && !status.errc &&
        ((completed && !impl->finalCheckpoint) ||
         (!completed && !checkpointDone && impl->checkpointClock.elapsed() >= 1500))) {
        impl->finalCheckpoint = completed;
        checkpointDone = false;
        impl->checkpointIdentity = fileIdentity(impl->stage, impl->files, impl->fingerprint);
        impl->handle.save_resume_data(lt::torrent_handle::flush_disk_cache);
        impl->resumePending = true;
        if (!completed) impl->checkpointClock.restart();
    }
    QString state = tr("Transferring");
    const bool finished = bool(status.errc) ||
        (impl->finishing && ((impl->finalCheckpoint && checkpointDone) || impl->checkpointClock.elapsed() > 3000));
    if (status.errc) state = tr("Torrent transfer failed: %1").arg(QString::fromStdString(status.errc.message()));
    else if (impl->finishing) state = finished ? tr("Completed • verified pieces staged • seeding stopped") : tr("Saving completed piece checkpoint");
    else if (status.flags & lt::torrent_flags::paused) state = tr("Paused");
    else if (status.is_finished) state = impl->allowSeeding
        ? tr("Completed • authorized seeding active") : tr("Completed • verified pieces staged • seeding stopped");
    else if (status.state == lt::torrent_status::checking_files) state = tr("Checking staged pieces");
    if (finished) {
        impl->session->remove_torrent(impl->handle);
        impl->handle = {};
        impl->poll.stop();
        impl->stageLock.reset();
    }
    emit updated(state, status.progress_ppm / 10000, status.total_payload_download,
                 status.total_payload_upload, status.download_payload_rate, status.num_peers);
}
