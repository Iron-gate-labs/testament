#include "browserdownloads.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QListWidget>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

namespace {
constexpr int historyLimit = 40;
constexpr int recordRole = Qt::UserRole + 3;
constexpr auto historyKey = "browser/downloadRecords";
QString destination(const QVariantMap &record) {
    return QDir(record.value("folder").toString()).filePath(record.value("name").toString());
}

bool completedFileExists(const QVariantMap &record) {
    const QFileInfo file(destination(record));
    const auto folder = record.value("folder").toString();
    return QDir::isAbsolutePath(folder) && QFileInfo(folder).canonicalFilePath() == folder &&
           file.isFile() && !file.isSymLink() && file.absolutePath() == folder;
}
}

BrowserDownloads::BrowserDownloads(QWidget *parent)
    : QWidget(parent), list(new QListWidget), saveTimer(new QTimer(this)) {
    auto *layout = new QVBoxLayout(this);
    auto *explanation = new QLabel(tr("Browser downloads resume only in the current session. For eligible HTTPS links, use Queue as recoverable download to resume through Downloads after a restart."));
    explanation->setWordWrap(true);
    layout->addWidget(explanation);
    list->setAccessibleName("Browser download queue");
    layout->addWidget(list, 1);
    auto *row = new QHBoxLayout;
    auto *cancel = new QPushButton("Cancel selected");
    auto *pause = new QPushButton("Pause selected");
    auto *location = new QPushButton("Open completed folder");
    auto *stage = new QPushButton("Add to transfer queue");
    auto *remove = new QPushButton("Remove record");
    auto *clear = new QPushButton("Clear history…");
    for (auto *button : {cancel, pause, location, stage}) row->addWidget(button);
    row->addStretch();
    layout->addLayout(row);
    auto *history = new QHBoxLayout;
    history->addWidget(remove);
    history->addWidget(clear);
    history->addStretch();
    layout->addLayout(history);
    saveTimer->setSingleShot(true);
    saveTimer->setInterval(1000);
    connect(saveTimer, &QTimer::timeout, this, &BrowserDownloads::save);

    bool recovered = false;
    const auto saved = QSettings().value(historyKey).toList();
    for (const auto &entry : saved.mid(qMax(0, saved.size() - historyLimit))) {
        auto record = entry.toMap();
        if (record.value("private").toBool() || record.value("name").toString().isEmpty()) continue;
        const auto state = record.value("state").toString();
        if (state == "Downloading" || state.isEmpty()) {
            record["state"] = "Interrupted";
            recovered = true;
        }
        record["restored"] = true;
        appendRecord(record);
    }
    if (recovered) save();

    const auto refreshControls = [=, this] {
        auto *item = list->currentItem();
        const bool live = item && active.contains(item);
        cancel->setEnabled(live);
        pause->setEnabled(live && bool(active.value(item).togglePause));
        pause->setText(item && item->data(recordRole).toMap().value("state") == "Paused"
                       ? "Resume selected" : "Pause selected");
        remove->setEnabled(item && !live);
        location->setEnabled(item && item->data(Qt::UserRole + 2).toBool());
        const auto record = item ? item->data(recordRole).toMap() : QVariantMap{};
        stage->setEnabled(stageCompletedFile && !live && record.value("state") == "Completed" &&
                          !record.value("private").toBool() && completedFileExists(record));
        clear->setEnabled(list->count() > active.size());
    };
    connect(list, &QListWidget::currentItemChanged, this, refreshControls);
    connect(list->model(), &QAbstractItemModel::rowsInserted, this, refreshControls);
    connect(list->model(), &QAbstractItemModel::rowsRemoved, this, refreshControls);
    connect(list, &QListWidget::itemChanged, this, refreshControls);
    refreshControls();
    connect(cancel, &QPushButton::clicked, this, [this] {
        const auto callback = active.value(list->currentItem()).cancel;
        if (callback) callback();
    });
    connect(pause, &QPushButton::clicked, this, [this] {
        const auto callback = active.value(list->currentItem()).togglePause;
        if (callback) callback();
    });
    connect(location, &QPushButton::clicked, this, [this] {
        const auto *item = list->currentItem();
        if (!item || !item->data(Qt::UserRole + 2).toBool()) return;
        const auto record = item->data(recordRole).toMap();
        if (completedFileExists(record))
            QDesktopServices::openUrl(QUrl::fromLocalFile(record.value("folder").toString()));
    });
    connect(stage, &QPushButton::clicked, this, [this] {
        auto *item = list->currentItem();
        if (!item || !stageCompletedFile || active.contains(item)) return;
        const auto record = item->data(recordRole).toMap();
        if (record.value("private").toBool() || record.value("state") != "Completed") return;
        const auto path = destination(record);
        if (!completedFileExists(record) || QFileInfo(path).size() != record.value("received").toLongLong()) {
            QMessageBox::warning(this, "Browser download", "The completed file is missing or its size changed.");
            return;
        }
        if (!stageCompletedFile(path))
            QMessageBox::warning(this, "Browser download", "The file could not be added to the transfer queue.");
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        auto *item = list->currentItem();
        if (!item || active.contains(item)) return;
        delete list->takeItem(list->currentRow());
        save();
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "Clear Browser download history",
            "Remove inactive download records? Downloaded files will be kept.",
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        for (int i = list->count() - 1; i >= 0; --i)
            if (!active.contains(list->item(i))) delete list->takeItem(i);
        save();
    });
}

QListWidgetItem *BrowserDownloads::appendRecord(const QVariantMap &record) {
    auto *item = new QListWidgetItem(list);
    item->setData(recordRole, record);
    render(item);
    return item;
}

void BrowserDownloads::render(QListWidgetItem *item) {
    const auto record = item->data(recordRole).toMap();
    const auto name = record.value("name").toString();
    const auto state = record.value("state").toString();
    const auto received = record.value("received").toLongLong();
    const auto total = record.value("total").toLongLong();
    QString bytes = QString::number(received) + " B";
    if (total >= 0) bytes += " / " + QString::number(total) + " B";
    item->setText(name + " · " + state + " · " + bytes);
    item->setData(Qt::UserRole, name);
    item->setData(Qt::UserRole + 1, record.value("folder"));
    const bool exists = state == "Completed" && completedFileExists(record);
    item->setData(Qt::UserRole + 2, exists);
    QString detail = destination(record);
    if (!record.value("origin").toString().isEmpty())
        detail.prepend(record.value("origin").toString() + '\n');
    if (state == "Completed") detail += exists ? "\nBrowser reported completion." : "\nFile is no longer at this destination.";
    if (state == "Paused" && record.value("restored").toBool())
        detail += "\nPaused in a previous session. Start a new download to fetch it again.";
    item->setToolTip(detail);
}

QListWidgetItem *BrowserDownloads::add(const QString &name, const QString &folder, const QUrl &source,
                                     bool privateDownload, std::function<void()> cancel,
                                     std::function<void()> togglePause) {
    int matching = 0;
    int oldestInactive = -1;
    for (int i = 0; i < list->count(); ++i) {
        auto *candidate = list->item(i);
        if (candidate->data(recordRole).toMap().value("private").toBool() != privateDownload) continue;
        ++matching;
        if (oldestInactive < 0 && !active.contains(candidate)) oldestInactive = i;
    }
    if (matching >= historyLimit) {
        if (oldestInactive < 0) return nullptr;
        delete list->takeItem(oldestInactive);
    }
    QUrl origin;
    if (!privateDownload) {
        origin.setScheme(source.scheme());
        origin.setHost(source.host());
        origin.setPort(source.port());
    }
    auto *item = appendRecord({{"name", name}, {"folder", folder}, {"private", privateDownload},
                               {"origin", origin.toString()}, {"state", "Downloading"},
                               {"received", 0}, {"total", -1}});
    active.insert(item, {std::move(cancel), std::move(togglePause)});
    render(item);
    if (!privateDownload) save();
    return item;
}

void BrowserDownloads::update(QListWidgetItem *item, const QString &state, qint64 received, qint64 total,
                              bool finished, bool complete) {
    if (!item) return;
    auto record = item->data(recordRole).toMap();
    const bool stateChanged = record.value("state").toString() != state;
    record["state"] = complete ? "Completed" : state;
    record["received"] = received;
    record["total"] = total;
    if (finished) active.remove(item);
    item->setData(recordRole, record);
    render(item);
    if (record.value("private").toBool()) return;
    if (finished || stateChanged) save();
    else if (!saveTimer->isActive()) saveTimer->start();
}

void BrowserDownloads::save() {
    saveTimer->stop();
    QVariantList records;
    for (int i = 0; i < list->count(); ++i) {
        auto record = list->item(i)->data(recordRole).toMap();
        if (record.value("private").toBool()) continue;
        record.remove("private");
        record.remove("restored");
        records.append(record);
    }
    QSettings settings;
    settings.setValue(historyKey, records);
    settings.sync();
}
