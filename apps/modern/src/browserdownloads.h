#pragma once
#include <QUrl>
#include <QVariantMap>
#include <QWidget>
#include <functional>

class QListWidget;
class QListWidgetItem;
class QTimer;

class BrowserDownloads final : public QWidget {
public:
    explicit BrowserDownloads(QWidget *parent = nullptr);
    QListWidgetItem *add(const QString &name, const QString &folder, const QUrl &source,
                         bool privateDownload, std::function<void()> cancel, std::function<void()> togglePause = {});
    void update(QListWidgetItem *item, const QString &state, qint64 received, qint64 total,
                bool finished, bool complete);

    std::function<bool(const QString &)> stageCompletedFile;
    std::function<bool(const QUrl &)> queueRecoverableLink;

private:
    QListWidgetItem *appendRecord(const QVariantMap &record);
    void render(QListWidgetItem *item);
    void save();
    QListWidget *list;
    QTimer *saveTimer;
    struct LiveControls {
        std::function<void()> cancel;
        std::function<void()> togglePause;
    };
    QHash<QListWidgetItem *, LiveControls> active;
};
