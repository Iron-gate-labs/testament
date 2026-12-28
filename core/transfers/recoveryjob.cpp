#include "recoveryjob.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSet>
#include <QTemporaryDir>
#include <QtEndian>

namespace {
struct RecoverySet {
    QStringList volumes;
    QHash<QByteArray, QString> names;
    QHash<QByteArray, qint64> lengths;
    QByteArray id;
};
bool safeName(const QString &name) {
    static const QRegularExpression allowed("^[A-Za-z0-9][A-Za-z0-9_. -]{0,127}$");
    return !name.endsWith('.') && !name.endsWith(' ') && allowed.match(name).hasMatch();
}
bool parseVolume(const QByteArray &bytes, RecoverySet &set, const std::atomic_bool &cancel) {
    qsizetype position = 0, packets = 0;
    while (position < bytes.size()) {
        if (cancel || ++packets > 20000 || bytes.size() - position < 64) return false;
        const auto *p = reinterpret_cast<const uchar *>(bytes.constData() + position);
        if (QByteArrayView(reinterpret_cast<const char *>(p), 8) != QByteArrayView("PAR2\0PKT", 8)) return false;
        const auto length = qFromLittleEndian<quint64>(p + 8);
        if (length < 64 || length % 4 || length > quint64(bytes.size() - position)) return false;
        const auto packet = QByteArrayView(bytes).sliced(position, qsizetype(length));
        const auto digest = QCryptographicHash::hash(packet.sliced(32), QCryptographicHash::Md5);
        if (packet.sliced(16, 16) != QByteArrayView(digest)) return false;
        const auto id = packet.sliced(32, 16).toByteArray();
        if (set.id.isEmpty()) set.id = id;
        if (set.id != id || packet.sliced(48, 8) != QByteArrayView("PAR 2.0\0", 8)) return false;
        const auto type = packet.sliced(56, 8);
        if (type == QByteArrayView("FileDesc", 8)) {
            if (length < 124 || length > 248) return false;
            const auto fileId = packet.sliced(64, 16).toByteArray();
            auto path = packet.sliced(120).toByteArray();
            while (path.endsWith('\0')) path.chop(1);
            const auto name = QString::fromLatin1(path);
            const auto size = qFromLittleEndian<quint64>(p + 112);
            if (!safeName(name) || size > 128 * 1024 * 1024 || set.names.size() >= 500) return false;
            if (set.names.contains(fileId) && (set.names.value(fileId) != name || set.lengths.value(fileId) != qint64(size))) return false;
            set.names.insert(fileId, name);
            set.lengths.insert(fileId, qint64(size));
        } else if (type != QByteArrayView("Main\0\0\0\0", 8) &&
                   type != QByteArrayView("IFSC\0\0\0\0", 8) &&
                   type != QByteArrayView("RecvSlic", 8) &&
                   type != QByteArrayView("Creator\0", 8)) return false;
        position += qsizetype(length);
    }
    return packets > 0;
}
bool copyPayload(const QFileInfo &from, const QString &to, const std::atomic_bool &cancel) {
    if (!from.isFile() || from.isSymLink() || from.size() > 128 * 1024 * 1024) return false;
    QFile in(from.absoluteFilePath()), out(to);
    if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
    qint64 bytes = 0;
    while (!in.atEnd()) {
        if (cancel) return false;
        const auto data = in.read(65536);
        bytes += data.size();
        if (bytes > from.size() || data.isEmpty() || out.write(data) != data.size()) return false;
    }
    return bytes == from.size() && out.flush();
}
}
RecoveryResult runRecovery(const QString &path, const QString &root, bool repair, const std::atomic_bool &cancel,
                           std::atomic<RecoveryPhase> *phase) {
    const QFileInfo archive(path);
    if (!archive.isFile() || archive.isSymLink() || !archive.fileName().endsWith(".par2", Qt::CaseInsensitive) ||
        !safeName(QString(archive.fileName()).replace('+', '_')) || archive.canonicalFilePath() != QDir::cleanPath(archive.absoluteFilePath()) ||
        !QDir().mkpath(root) || QFileInfo(root).canonicalFilePath() != QDir::cleanPath(QFileInfo(root).absoluteFilePath()))
        return {"Select a local PAR2 archive and a safe staging directory.", {}, {}};
    QTemporaryDir stage(QDir(root).filePath("recovery-XXXXXX"));
    if (!stage.isValid()) return {"Could not create recovery staging.", {}, {}};
    QDir working(stage.path());
    const auto source = archive.dir();
    const auto base = archive.completeBaseName().section(QRegularExpression("\\.vol[0-9]+\\+[0-9]+$"), 0, 0);
    const QRegularExpression volume("^" + QRegularExpression::escape(base) +
        "(?:\\.vol[0-9]+\\+[0-9]+)?\\.par2$", QRegularExpression::CaseInsensitiveOption);
    RecoverySet set;
    qint64 total = 0;
    for (const auto &name : source.entryList({"*.par2", "*.PAR2"}, QDir::Files)) {
        if (!volume.match(name).hasMatch()) continue;
        const QFileInfo entry(source.filePath(name));
        QFile file(entry.filePath());
        total += entry.size();
        if (cancel) return {"Cancelled", {}, {}};
        if (total > 32 * 1024 * 1024 || set.volumes.size() >= 80 || entry.isSymLink() ||
            !safeName(QString(name).replace('+', '_')) || !file.open(QIODevice::ReadOnly))
            return {"Unsafe or oversized recovery set.", {}, {}};
        const auto bytes = file.read(32 * 1024 * 1024 + 1);
        if (bytes.size() != entry.size() || !parseVolume(bytes, set, cancel))
            return {cancel ? "Cancelled" : "Malformed, unsupported or unsafe PAR2 packet.", {}, {}};
        QFile out(working.filePath(name));
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly) || out.write(bytes) != bytes.size() || !out.flush())
            return {"Could not stage recovery packets.", {}, {}};
        set.volumes << name;
    }
    if (!set.volumes.contains(archive.fileName()) || set.names.isEmpty()) return {"No supported recovery set found.", {}, {}};
    QStringList missing;
    QSet<QString> folded;
    for (const auto &name : set.volumes) folded.insert(name.toCaseFolded());
    qint64 prospective = 0;
    for (auto it = set.names.cbegin(); it != set.names.cend(); ++it) {
        if (cancel) return {"Cancelled", {}, {}};
        const auto name = it.value();
        if (folded.contains(name.toCaseFolded())) return {"Recovery set has conflicting filenames.", {}, {}};
        folded.insert(name.toCaseFolded());
        const QFileInfo from(source.filePath(name));
        prospective += qMax(from.size(), set.lengths.value(it.key()));
        if (prospective > 128 * 1024 * 1024) return {"Recovery payload budget exceeded.", {}, {}};
        if (from.isSymLink()) return {"Symbolic links cannot be recovered.", {}, {}};
        if (!from.exists()) missing << name;
        else if (!copyPayload(from, working.filePath(name), cancel))
            return {cancel ? "Cancelled" : "Could not stage a payload file.", {}, {}};
    }
    QString program = qEnvironmentVariable("TESTAMENT_PAR2");
    if (program.isEmpty() || !QFileInfo(program).isExecutable())
        program = QStandardPaths::findExecutable("par2");
    if (program.isEmpty()) {
        const auto beside = QCoreApplication::applicationDirPath() + "/par2";
        if (QFileInfo(beside).isExecutable()) program = beside;
    }
    if (program.isEmpty())
        return {"PAR2 recovery needs the par2 program from par2cmdline. Install that package, or set TESTAMENT_PAR2 to the program. Testament does not bundle par2.", {}, {}};
    const auto invoke = [&](bool fix) {
        RecoveryResult result;
        QProcess process;
        process.setWorkingDirectory(stage.path());
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(program, {fix ? "r" : "v", "-t2", "-T1", "-m32", archive.fileName()});
        if (!process.waitForStarted(1500)) return RecoveryResult{"Could not start PAR2.", {}, {}};
        QElapsedTimer timer;
        timer.start();
        QByteArray captured;
        do {
            process.waitForReadyRead(80);
            const auto bytes = process.readAll();
            if (captured.size() < 32768) captured += bytes.left(32768 - captured.size());
            if (cancel || timer.elapsed() > 30000) {
                process.kill();
                process.waitForFinished(1500);
                return RecoveryResult{cancel ? "Cancelled" : "Recovery command timed out.", {}, {}};
            }
        } while (process.state() != QProcess::NotRunning);
        result.details = (missing.isEmpty() ? QString{} : "Missing at start: " + missing.join(", ") + "\n\n") +
            QString::fromLocal8Bit(captured);
        result.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
        result.status = result.exitCode == 0 ? "Verified healthy" : result.exitCode == 1 ? "Damaged or missing • sufficient recovery" :
                        result.exitCode == 2 ? "Insufficient recovery data" : "PAR2 reported an error.";
        return result;
    };
    if (phase) *phase = RecoveryPhase::Verifying;
    auto result = invoke(false);
    if (!repair || result.exitCode != 1 || cancel) return result;
    if (phase) *phase = RecoveryPhase::Repairing;
    result = invoke(true);
    if (result.exitCode != 0) return result;
    if (phase) *phase = RecoveryPhase::CheckingRepair;
    result = invoke(false);
    if (result.exitCode == 0 && !cancel) {
        stage.setAutoRemove(false);
        result.status = "Repaired and verified in a separate staging directory";
        result.staged = stage.path();
    }
    return result;
}
