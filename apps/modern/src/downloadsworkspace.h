#pragma once
#include "transferqueue.h"
#include <QWidget>
#include <functional>

class QLabel;
class QAction;
class QTableWidget;
class QComboBox;
class QPushButton;

class BrowserDownloads;

class DownloadsWorkspace : public QWidget {
public:
    explicit DownloadsWorkspace(QWidget *parent);
    BrowserDownloads *browserDownloads() const { return browserQueue; }
    TransferQueue queue;
    bool queueUrl();
    bool openJob(const QString &id);
    std::function<bool(const QString &,const QString &,const TransferJob &)> importResource;
    std::function<void(const TransferJob &)> saveResource;
private:
    BrowserDownloads *browserQueue = nullptr;
    QTableWidget *table;
    QComboBox *filter;
    QLabel *detail;
    QPushButton *startButton, *cancelButton, *pauseButton;
    QAction *removeButton, *folderButton, *priorityButton, *importButton, *studyButton, *discardButton;
    QTimer redraw;
    void refresh();
    void selection();
    TransferJob selected() const;
};
