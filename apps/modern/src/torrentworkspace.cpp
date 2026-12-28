#include <QCheckBox>
#include "savedpanels.h"
#include "torrentworkspace.h"
#include "torrentjob.h"
#include <QDir>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>
#include <QTabWidget>
#include <QVBoxLayout>

static QWidget *torrentPanel(const QString &root, const QString &key, QWidget *parent) {
    auto *page = new QWidget(parent);
    auto *view = new QVBoxLayout(page);
    auto *row = new QHBoxLayout;
    auto *source = new QToolButton;
    source->setText("Torrent source");
    source->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(source);
    source->setMenu(menu);
    auto *import = menu->addAction("Import torrent file…");
    auto *magnet = menu->addAction("Inspect magnet…");
    auto *start = new QPushButton("Start");
    auto *pause = new QPushButton("Pause");
    pause->setCheckable(true);
    auto *cancel = new QPushButton("Cancel");
    auto *peer = new QSpinBox;
    peer->setRange(1, 65535);
    peer->setValue(6881);
    peer->setAccessibleName("Loopback peer port");
    row->addWidget(source);
    row->addWidget(new QLabel("127.0.0.1 port"));
    row->addWidget(peer);
    row->addWidget(start);
    row->addWidget(pause);
    row->addWidget(cancel);
    view->addLayout(row);
    auto *notice = new QLabel("Local fixture peers only. A running torrent can upload verified pieces.");
    notice->setWordWrap(true);
    view->addWidget(notice);
    auto *seed = new QCheckBox("Continue uploading to the selected peer after completion");
    seed->setToolTip("Applies only to this run. Pause or Cancel to stop uploading.");
    view->addWidget(seed);
    auto *files = new QListWidget;
    files->setAccessibleName("Torrent files and selection");
    view->addWidget(files, 1);
    auto *progress = new QProgressBar;
    view->addWidget(progress);
    auto *state = new QLabel("Import metadata to choose files.");
    state->setTextFormat(Qt::PlainText);
    state->setWordWrap(true);
    view->addWidget(state);
    auto *job = new TorrentJob(page);
    const auto controls = [=] {
        const bool active = job->active();
        source->setEnabled(!active);
        files->setEnabled(!active);
        peer->setEnabled(!active);
        seed->setEnabled(!active);
        const bool metadataOnly = files->count() == 0 && !job->fingerprint().isEmpty();
        start->setText(metadataOnly ? "Fetch metadata" : "Start");
        start->setEnabled(!active && (metadataOnly || files->count() > 0));
        pause->setEnabled(active);
        cancel->setEnabled(active);
        if (!active) pause->setChecked(false);
    };
    const auto list = [=](const QVariantList &saved, bool savedSelection = false) {
        const QSignalBlocker block(files);
        files->clear();
        const auto entries = job->files();
        for (int i = 0; i < entries.size(); ++i) {
            auto *item = new QListWidgetItem(QString("%1 · %2 bytes").arg(entries[i].name).arg(entries[i].size), files);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(!savedSelection || saved.contains(i) ? Qt::Checked : Qt::Unchecked);
        }
        controls();
    };
    QSettings settings;
    const auto savedMetadata = settings.value(key + "/metadataBytes").toByteArray();
    if (!savedMetadata.isEmpty() && job->load(savedMetadata)) {
        list(settings.value(key + "/selection").toList(), settings.contains(key + "/selection"));
        peer->setValue(settings.value(key + "/peerPort", 6881).toInt());
        state->setText(settings.value(key + "/paused", false).toBool()
            ? "Restored paused job. Start to authorize network activity again."
            : "Restored queued job. Start to authorize network activity.");
    }
    controls();
    const auto selectedFiles = [=] {
        QVariantList result;
        for (int i = 0; i < files->count(); ++i)
            if (files->item(i)->checkState() == Qt::Checked) result << i;
        return result;
    };
    QObject::connect(files, &QListWidget::itemChanged, page, [=] {
        QSettings settings;
        settings.setValue(key + "/selection", selectedFiles());
        settings.sync();
    });
    QObject::connect(peer, &QSpinBox::valueChanged, page, [=](int port) {
        QSettings settings;
        settings.setValue(key + "/peerPort", port);
        settings.sync();
    });
    QObject::connect(import, &QAction::triggered, page, [=] {
        const auto path = QFileDialog::getOpenFileName(page, "Import torrent", {}, "Torrent (*.torrent)");
        if (path.isEmpty()) return;
        QFile file(path);
        QByteArray bytes;
        if (QFileInfo(path).isFile() && file.open(QIODevice::ReadOnly)) bytes = file.read(1024 * 1024 + 1);
        if (!job->load(bytes)) {
            list({});
            state->setText(job->error());
            return;
        }
        list({});
        QSettings settings;
        settings.setValue(key + "/metadataBytes", bytes);
        settings.remove(key + "/selection");
        settings.remove(key + "/paused");
        state->setText("Queued " + job->fingerprint());
    });
    QObject::connect(magnet, &QAction::triggered, page, [=] {
        const auto link = QInputDialog::getText(page, "Inspect magnet", "Magnet URI");
        if (link.isEmpty()) return;
        if (!job->inspectMagnet(link)) { state->setText("Unsupported magnet URI."); return; }
        list({});
        state->setText("Magnet hash " + job->fingerprint() + " · choose a loopback peer to fetch metadata.");
    });
    QObject::connect(start, &QPushButton::clicked, page, [=] {
        auto *tabs = qobject_cast<QTabWidget *>(page->parentWidget() ? page->parentWidget()->parentWidget() : nullptr);
        if (tabs) {
            int active = 0;
            for (auto *other : tabs->findChildren<TorrentJob *>()) {
                if (other == job) continue;
                if (other->active()) ++active;
                if (other->fingerprint() == job->fingerprint()) {
                    state->setText("This torrent is already in another queue panel.");
                    return;
                }
            }
            if (active >= qBound(1, QSettings().value("torrent/concurrency", 2).toInt(), 4)) {
                state->setText("The concurrent job limit has been reached.");
                return;
            }
        }
        if (files->count() == 0) {
            if (!job->fetchMetadata(peer->value())) state->setText(job->error());
            controls();
            return;
        }
        QList<int> selected;
        for (const auto &index : selectedFiles()) selected << index.toInt();
        if (selected.isEmpty()) { state->setText("Select at least one file."); return; }
        const auto base = QDir(root).filePath("torrents");
        const auto stage = QDir(base).filePath(job->fingerprint());
        if (!QDir().mkpath(base) || QFileInfo(base).canonicalFilePath() != QDir::cleanPath(QFileInfo(base).absoluteFilePath())) {
            state->setText("Staging path cannot be used.");
            return;
        }
        if (!QFileInfo::exists(stage)) {
            if (!QDir().mkdir(stage) || !QFile::setPermissions(stage, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) {
                state->setText("Could not create private staging.");
                return;
            }
        }
        if (!job->start(stage, selected, peer->value(), seed->isChecked())) { state->setText(job->error()); return; }
        QSettings settings;
        settings.setValue(key + "/selection", selectedFiles());
        settings.setValue(key + "/peerPort", peer->value());
        settings.setValue(key + "/paused", false);
        settings.sync();
        seed->setChecked(false);
        controls();
    });
    QObject::connect(job, &TorrentJob::metadataAvailable, page, [=](const QByteArray &bytes) {
        QSettings settings;
        settings.setValue(key + "/metadataBytes", bytes);
        settings.remove(key + "/selection");
        settings.remove(key + "/paused");
        list({});
        state->setText("Metadata verified. Select files and authorize Start.");
    });
    QObject::connect(pause, &QPushButton::toggled, job, [=](bool paused) {
        if (!job->active()) return;
        QSettings settings;
        settings.setValue(key + "/paused", paused);
        settings.sync();
        job->pause(paused);
    });
    QObject::connect(cancel, &QPushButton::clicked, job, &TorrentJob::cancel);
    QObject::connect(job, &TorrentJob::updated, page, [=](const QString &text, int percent,
                         qint64 down, qint64 up, int speed, int peers) {
        state->setText(QString("%1\nReceived %2 B · uploaded %3 B · %4 B/s · %5 peers")
                       .arg(text).arg(down).arg(up).arg(speed).arg(peers));
        progress->setValue(percent);
        controls();
    });
    return page;
}

QWidget *createTorrentWorkspace(const QString &root, QWidget *parent) {
    return createSavedPanels("torrent", "job", parent, [root](const QString &key, QWidget *owner) {
        return torrentPanel(root, key, owner);
    });
}
