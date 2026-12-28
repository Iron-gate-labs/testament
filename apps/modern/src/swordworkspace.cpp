#include "swordworkspace.h"
#include "swordadapter.h"
#include <QComboBox>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <atomic>
#include <memory>

QWidget *createSwordWorkspace(QWidget *parent) {
    auto *page = new QWidget(parent);
    auto *layout = new QVBoxLayout(page);
    auto *label = new QLabel("Experimental local SWORD reader");
    layout->addWidget(label);
    auto *row = new QHBoxLayout;
    auto *choose = new QPushButton("Register local root…");
    auto *modules = new QComboBox;
    modules->setAccessibleName("Local SWORD module");
    auto *ref = new QLineEdit;
    ref->setPlaceholderText("OSIS reference, e.g. Gen.1.1");
    ref->setMaxLength(40);
    auto *read = new QPushButton("Read");
    row->addWidget(choose);
    row->addWidget(modules, 1);
    row->addWidget(ref, 1);
    row->addWidget(read);
    auto *search = new QPushButton("Search module…");
    search->setEnabled(false);
    row->addWidget(search);
    layout->addLayout(row);
    auto *indexStatus = new QLabel;
    indexStatus->setAccessibleName("SWORD search progress");
    layout->addWidget(indexStatus);
    auto *cancel = new QPushButton("Cancel search");
    row->addWidget(cancel);
    cancel->hide();
    auto *content = new QPlainTextEdit;
    content->setReadOnly(true);
    layout->addWidget(content, 1);
    auto *watcher = new QFutureWatcher<SwordResult>(page);
    struct Progress {
        std::atomic_int percent{-1};
        std::atomic_bool cancelled{false};
    };
    auto progress = std::make_shared<Progress>();
    auto *update = new QTimer(page);
    update->setInterval(100);
    QObject::connect(update, &QTimer::timeout, page, [=] {
        const auto percent = progress->percent.load();
        if (progress->cancelled) indexStatus->setText("Waiting for the indexing engine to release its temporary files…");
        else if (percent == 100) indexStatus->setText("Searching the completed temporary index…");
        else if (percent >= 0) indexStatus->setText(QString("Indexing module: %1%").arg(percent));
    });
    QObject::connect(cancel, &QPushButton::clicked, page, [=] {
        progress->cancelled = true;
        cancel->setEnabled(false);
    });
    QObject::connect(page, &QObject::destroyed, [progress] { progress->cancelled = true; });
    const auto inspect = [=](const QString &root, const QString &module, const QString &reference) {
        if (root.isEmpty() || watcher->isRunning()) return;
        choose->setEnabled(false);
        read->setEnabled(false);
        search->setEnabled(false);
        content->setPlainText("Reading local module…");
        watcher->setFuture(QtConcurrent::run(inspectSword, root, module, reference));
    };
    QObject::connect(watcher, &QFutureWatcher<SwordResult>::finished, page, [=] {
        update->stop();
        cancel->hide();
        indexStatus->clear();
        const auto result = watcher->result();
        if (!result.modules.isEmpty() && modules->count() == 0) {
            const QSignalBlocker block(modules);
            modules->addItems(result.modules);
        }
        choose->setEnabled(true);
        read->setEnabled(modules->count() > 0);
        search->setEnabled(modules->count() > 0);
        content->setPlainText(result.error.isEmpty() ? result.text : result.error);
    });
    QObject::connect(choose, &QPushButton::clicked, page, [=] {
        const auto root = QFileDialog::getExistingDirectory(page, "Choose a local SWORD root with mods.d");
        if (root.isEmpty()) return;
        QSettings().setValue("sword/experimentalRoot", root);
        const QSignalBlocker block(modules);
        modules->clear();
        inspect(root, {}, {});
    });
    QObject::connect(read, &QPushButton::clicked, page, [=] {
        inspect(QSettings().value("sword/experimentalRoot").toString(), modules->currentText(), ref->text().trimmed());
    });
    QObject::connect(modules, &QComboBox::activated, page, [=] {
        inspect(QSettings().value("sword/experimentalRoot").toString(), modules->currentText(), {});
    });
    QObject::connect(search, &QPushButton::clicked, page, [=] {
        if (watcher->isRunning()) return;
        const auto query = QInputDialog::getText(page, "SWORD search", "Search word");
        if (query.isEmpty()) return;
        const auto root = QSettings().value("sword/experimentalRoot").toString();
        const auto module = modules->currentText();
        choose->setEnabled(false);
        read->setEnabled(false);
        search->setEnabled(false);
        content->setPlainText("Building a disposable search index…");
        progress->cancelled = false;
        progress->percent = -1;
        cancel->setEnabled(true);
        cancel->show();
        update->start();
        watcher->setFuture(QtConcurrent::run([root, module, query, progress] {
            return searchSword(root, module, query.trimmed(), [progress](int percent) {
                progress->percent = percent;
                return !progress->cancelled;
            });
        }));
    });
    read->setEnabled(false);
    const auto saved = QSettings().value("sword/experimentalRoot").toString();
    if (!saved.isEmpty()) QTimer::singleShot(0, page, [=] { inspect(saved, {}, {}); });
    return page;
}
