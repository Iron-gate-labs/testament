#include "modemtransfer.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

ModemTransfer::ModemTransfer(QObject *parent) : QObject(parent) {
    deadline.setSingleShot(true);
    connect(&deadline, &QTimer::timeout, this, [this] { abort(tr("Transfer timed out.")); });
    connect(&process, &QProcess::readyReadStandardOutput, this, [this] {
        const auto bytes = process.readAllStandardOutput();
        if (!failure.isEmpty()) return;
        outgoing += bytes.size();
        if (outgoing > 128 * 1024 * 1024) {
            abort(tr("Transfer exceeded the stream limit."));
            return;
        }
        emit transmit(bytes);
        emit progress(incoming, outgoing);
    });
    connect(&process, &QProcess::readyReadStandardError, this, [this] { process.readAllStandardError(); });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        deadline.stop();
        emit finished(false, tr("Could not start the modem utility."));
    });
    connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus status) {
        deadline.stop();
        const bool ok = failure.isEmpty() && code == 0 && status == QProcess::NormalExit;
        emit finished(ok, ok ? tr("Transfer completed.") :
                      failure.isEmpty() ? tr("Modem transfer failed (%1).").arg(code) : failure);
    });
}
ModemTransfer::~ModemTransfer() {
    disconnect();
    process.disconnect(this);
    if (active()) { process.kill(); process.waitForFinished(1000); }
}
bool ModemTransfer::start(const QString &protocol, bool receiving, const QString &path) {
    if (active()) return false;
    const auto tag = protocol == "XMODEM" ? "x" : protocol == "YMODEM" ? "b" : protocol == "ZMODEM" ? "z" : "";
    if (!*tag) return false;
    const auto program = QStandardPaths::findExecutable(QString("lrzsz-%1%2").arg(receiving ? "r" : "s", tag));
    const QFileInfo target(path);
    if (program.isEmpty()) return false;
    const bool xmodem = protocol == "XMODEM";
    const QFileInfo folder((receiving && !xmodem) ? path : target.absolutePath());
    if (!folder.isDir() || folder.isSymLink() || folder.canonicalFilePath() != QDir::cleanPath(folder.absoluteFilePath()))
        return false;
    if ((!receiving || xmodem) &&
        !QRegularExpression("^[A-Za-z0-9][A-Za-z0-9_. -]{0,127}$").match(target.fileName()).hasMatch())
        return false;
    if (receiving && !QDir(folder.absoluteFilePath()).isEmpty()) return false;
    if (!receiving && (!target.isFile() || target.isSymLink() || target.size() > 64 * 1024 * 1024))
        return false;
    QStringList args{xmodem ? "-X" : protocol == "YMODEM" ? "-g" : "-Z", "-b"};
    if (receiving) args << "-R" << "-p" << "-t" << "100";
    if (!receiving || xmodem) args << target.fileName();
    process.setWorkingDirectory(folder.absoluteFilePath());
#ifdef Q_OS_UNIX
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
#endif
    QProcessEnvironment environment;
    environment.insert("PATH", "/usr/bin");
    environment.insert("LANG", "C");
    process.setProcessEnvironment(environment);
    incoming = outgoing = 0;
    failure.clear();
    deadline.start(120000);
    process.start(program, args);
    return true;
}
void ModemTransfer::receive(const QByteArray &bytes) {
    if (!active() || !failure.isEmpty()) return;
    incoming += bytes.size();
    if (incoming > 128 * 1024 * 1024 || process.bytesToWrite() > 1024 * 1024
        || process.write(bytes) != bytes.size()) {
        abort(tr("Transfer exceeded the input or buffering limit."));
        return;
    }
    emit progress(incoming, outgoing);
}
void ModemTransfer::abort(const QString &message) {
    if (!active()) return;
    failure = message;
    process.kill();
}
void ModemTransfer::cancel() { abort(tr("Transfer cancelled.")); }
