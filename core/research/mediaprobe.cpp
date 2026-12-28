#include "mediaprobe.h"
#include "localmedia.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

MediaProbe::MediaProbe(QObject *parent) : QObject(parent) {
    deadline.setSingleShot(true);
    connect(&deadline, &QTimer::timeout, this, [this] {
        failure = tr("Metadata inspection timed out.");
        process.kill();
    });
    connect(&process, &QProcess::readyReadStandardOutput, this, [this] {
        const auto bytes = process.readAllStandardOutput();
        if (bytes.size() > 128 * 1024 - output.size()) {
            failure = tr("Metadata output exceeded the limit.");
            process.kill();
        } else output += bytes;
    });
    connect(&process, &QProcess::readyReadStandardError, this, [this] { process.readAllStandardError(); });
    connect(&process, &QProcess::errorOccurred, this, [this](auto error) {
        if (error == QProcess::FailedToStart) {
            deadline.stop();
            emit finished({}, tr("FFprobe could not be started."));
        }
    });
    connect(&process, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), this, [this](int code, auto status) {
        deadline.stop();
        if (!failure.isEmpty() || code != 0 || status != QProcess::NormalExit) {
            emit finished({}, failure.isEmpty() ? tr("Could not read supported local media.") : failure);
            return;
        }
        const auto doc = QJsonDocument::fromJson(output);
        const auto format = doc.object().value("format").toObject();
        if (format.isEmpty()) { emit finished({}, tr("No recognized media metadata.")); return; }
        QStringList lines{tr("Format: %1").arg(format.value("format_name").toString())};
        const auto duration = format.value("duration").toString();
        if (!duration.isEmpty()) lines << tr("Duration: %1 seconds").arg(duration);
        for (const auto &value : doc.object().value("streams").toArray()) {
            const auto stream = value.toObject();
            auto line = stream.value("codec_type").toString() + " · " + stream.value("codec_name").toString();
            if (stream.value("width").toInt() > 0)
                line += QString(" · %1 × %2").arg(stream.value("width").toInt()).arg(stream.value("height").toInt());
            lines << line;
        }
        emit finished(lines.join('\n'), {});
    });
}
MediaProbe::~MediaProbe() {
    disconnect();
    process.disconnect(this);
    if (process.state() != QProcess::NotRunning) { process.kill(); process.waitForFinished(1000); }
}
bool MediaProbe::start(const QString &path) {
    const auto media = inspectLocalMedia(path);
    const auto program = QStandardPaths::findExecutable("ffprobe");
    if (program.isEmpty() || media.path.isEmpty() || process.state() != QProcess::NotRunning) return false;
    failure.clear();
    output.clear();
    deadline.start(7000);
    process.start(program, {"-v", "error", "-protocol_whitelist", "file",
        "-format_whitelist", "wav,mp3,flac,ogg,mov,matroska,avi,aac,mpeg,mpegts",
        "-max_alloc", "33554432", "-probesize", "2097152", "-analyzeduration", "2000000",
        "-show_entries", "format=format_name,duration:stream=codec_type,codec_name,width,height", "-of", "json", media.path});
    return true;
}
void MediaProbe::cancel() {
    if (process.state() != QProcess::NotRunning) {
        failure = tr("Metadata inspection cancelled.");
        process.kill();
    }
}
