#include "recoveryworkspace.h"
#include "recoveryjob.h"
#include <QFileDialog>
#include <QFutureWatcher>
#include <QLabel>
#include <QFileInfo>
#include <QSettings>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QTimer>
#include <QtConcurrentRun>
#include <memory>

QWidget *createRecoveryWorkspace(const QString &root, QWidget *parent,
        std::function<QString()> selectedJob, std::function<QString(const QString &)> destination) {
    auto *page = new QWidget(parent);
    auto *layout = new QVBoxLayout(page);
    auto *row = new QHBoxLayout;
    auto *verify = new QPushButton("Verify recovery set…");
    auto *repair = new QPushButton("Repair recovery set…");
    auto *association = new QPushButton("Show selected download’s recovery set");
    auto *cancel = new QPushButton("Cancel");
    cancel->setEnabled(false);
    row->addWidget(verify);
    row->addWidget(repair);
    row->addWidget(cancel);
    row->addStretch();
    layout->addLayout(row);
    layout->addWidget(association, 0, Qt::AlignLeft);
    auto *status = new QLabel("Choose a local .par2 file. Related volumes and payloads are read from its folder.");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *details = new QPlainTextEdit;
    details->setReadOnly(true);
    layout->addWidget(details, 1);
    auto *watcher = new QFutureWatcher<RecoveryResult>(page);
    auto stop = std::make_shared<std::atomic_bool>(false);
    auto phase = std::make_shared<std::atomic<RecoveryPhase>>(RecoveryPhase::Staging);
    auto *updates = new QTimer(page);
    updates->setInterval(100);
    QObject::connect(updates, &QTimer::timeout, page, [=] {
        if (*stop) {
            status->setText("Cancelling recovery operation…");
            return;
        }
        switch (phase->load()) {
        case RecoveryPhase::Staging: status->setText("Validating and staging files…"); break;
        case RecoveryPhase::Verifying: status->setText("Verifying staged files…"); break;
        case RecoveryPhase::Repairing: status->setText("Repairing staged files…"); break;
        case RecoveryPhase::CheckingRepair: status->setText("Verifying repaired files…"); break;
        }
    });
    QObject::connect(association, &QPushButton::clicked, page, [=] {
        const auto id = selectedJob();
        if (id.isEmpty()) {
            status->setText("Select a download in the queue first.");
            details->clear();
            return;
        }
        QSettings settings;
        const auto file = settings.value("recovery/sets/" + id).toString();
        status->setText(file.isEmpty() ? "No recovery set is associated with this download."
                                     : settings.value("recovery/status/" + id, "Verification pending.").toString());
        details->setPlainText(file);
    });
    auto associated = std::make_shared<QString>();
    QObject::connect(page, &QObject::destroyed, [stop] { *stop = true; });
    const auto choose = [=](bool fixing) {
        if (watcher->isRunning()) return;
        const auto id = selectedJob();
        const auto remembered = id.isEmpty() ? QString{} : QSettings().value("recovery/sets/" + id).toString();
        const QFileInfo staged(id.isEmpty() ? QString{} : destination(id));
        const auto initial = !remembered.isEmpty() ? remembered : id.isEmpty() ? QString{} :
            staged.isFile() && staged.suffix().compare("par2", Qt::CaseInsensitive) == 0
                ? staged.absoluteFilePath() : staged.absolutePath();
        const auto file = QFileDialog::getOpenFileName(page, "Choose a PAR2 recovery set", initial, "PAR2 files (*.par2 *.PAR2)");
        if (file.isEmpty()) return;
        if (fixing && QMessageBox::question(page, "Repair in staging",
            "Attempt repair on a separate copy? Source files are preserved.") != QMessageBox::Yes) return;
        *associated = id;
        if (!id.isEmpty()) {
            QSettings settings;
            settings.setValue("recovery/sets/" + id, file);
            settings.setValue("recovery/status/" + id, fixing ? "Repair outcome unavailable." : "Verification outcome unavailable.");
            settings.sync();
        }
        *stop = false;
        *phase = RecoveryPhase::Staging;
        updates->start();
        association->setEnabled(false);
        verify->setEnabled(false);
        repair->setEnabled(false);
        cancel->setEnabled(true);
        details->clear();
        status->setText(fixing ? "Checking and repairing a staged copy…" : "Checking the recovery set…");
        watcher->setFuture(QtConcurrent::run([=] { return runRecovery(file, root, fixing, *stop, phase.get()); }));
    };
    QObject::connect(verify, &QPushButton::clicked, page, [=] { choose(false); });
    QObject::connect(repair, &QPushButton::clicked, page, [=] { choose(true); });
    QObject::connect(cancel, &QPushButton::clicked, page, [=] { *stop = true; });
    QObject::connect(watcher, &QFutureWatcher<RecoveryResult>::finished, page, [=] {
        updates->stop();
        const auto result = watcher->result();
        association->setEnabled(true);
        verify->setEnabled(true);
        repair->setEnabled(true);
        cancel->setEnabled(false);
        status->setText(result.status + (result.staged.isEmpty() ? QString{} : "\n" + result.staged));
        details->setPlainText(result.details);
        if (!associated->isEmpty()) QSettings().setValue("recovery/status/" + *associated, result.status);
    });
    return page;
}
