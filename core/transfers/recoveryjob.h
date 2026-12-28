#pragma once
#include <QString>
#include <atomic>

enum class RecoveryPhase { Staging, Verifying, Repairing, CheckingRepair };

struct RecoveryResult {
    QString status, details, staged;
    int exitCode = -1;
};
RecoveryResult runRecovery(const QString &archive, const QString &stagingRoot, bool repair,
                           const std::atomic_bool &cancel, std::atomic<RecoveryPhase> *phase = nullptr);
