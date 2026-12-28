#include "nativecatalogue.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <cmath>

#ifdef TESTAMENT_NATIVE_SIGNATURES
#include <sodium.h>
#endif

bool nativeSignaturesAvailable() {
#ifdef TESTAMENT_NATIVE_SIGNATURES
    static const bool ready = sodium_init() >= 0;
    return ready;
#else
    return false;
#endif
}

NativeRelease signedNativeRelease(const QByteArray &envelope, const QByteArray &pinnedKey,
                                  const QString &id, QString &error) {
    error.clear();
#ifdef TESTAMENT_NATIVE_SIGNATURES
    static const QRegularExpression hexKey(R"(^[0-9a-fA-F]{64}\z)");
    static const QRegularExpression hexSignature(R"(^[0-9a-fA-F]{128}\z)");
    if (!nativeSignaturesAvailable() || envelope.size() > 96 * 1024 ||
        !hexKey.match(QString::fromLatin1(pinnedKey)).hasMatch()) {
        error = "The signed catalogue or trusted public key cannot be read.";
        return {};
    }
    const auto wrapper = QJsonDocument::fromJson(envelope).object();
    const auto signature = wrapper.value("signature").toString();
    const auto decoded = QByteArray::fromBase64Encoding(wrapper.value("payload").toString().toLatin1(),
                                                        QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || decoded.decoded.isEmpty() || decoded.decoded.size() > 64 * 1024 || !hexSignature.match(signature).hasMatch()) {
        error = "The update catalogue envelope is invalid.";
        return {};
    }
    const auto key = QByteArray::fromHex(pinnedKey);
    const auto bytes = QByteArray::fromHex(signature.toLatin1());
    if (crypto_sign_verify_detached(reinterpret_cast<const unsigned char *>(bytes.constData()),
        reinterpret_cast<const unsigned char *>(decoded.decoded.constData()), static_cast<unsigned long long>(decoded.decoded.size()),
        reinterpret_cast<const unsigned char *>(key.constData())) != 0) {
        error = "The update catalogue signature does not match the trusted public key.";
        return {};
    }
    const auto catalogue = QJsonDocument::fromJson(*decoded).object();
    if (catalogue.value("format") != "testament-native-updates" || catalogue.value("formatVersion").toInt() != 1 ||
        !catalogue.value("releases").isObject()) {
        error = "Unsupported signed update catalogue.";
        return {};
    }
    const auto releases = catalogue.value("releases").toObject();
    if (!releases.contains(id)) {
        error = "The signed catalogue has no release for this collection.";
        return {};
    }
    const auto row = releases.value(id).toObject();
    const auto version = row.value("version").toDouble();
    const auto size = row.value("bytes").toDouble();
    const auto records = row.value("records").toDouble();
    const auto edition = row.value("edition").toString();
    const auto digest = row.value("sha256").toString();
    static const QRegularExpression sha(R"(^[a-f0-9]{64}\z)"), controls(R"([\p{Cc}\p{Cf}])");
    if (version < 2 || version > 1000000000 || std::floor(version) != version || size < 1 || size > 128 * 1024 * 1024 ||
        std::floor(size) != size || records < 0 || records > 250000 || std::floor(records) != records ||
        !sha.match(digest).hasMatch() || edition.trimmed().isEmpty() || edition.size() > 180 || edition.contains(controls)) {
        error = "The signed release metadata is outside Testament’s supported limits.";
        return {};
    }
    return {int(version), edition, digest.toLatin1(), qint64(size), int(records)};
#else
    Q_UNUSED(envelope);
    Q_UNUSED(pinnedKey);
    Q_UNUSED(id);
    error = "This build lacks native catalogue signature verification.";
    return {};
#endif
}
