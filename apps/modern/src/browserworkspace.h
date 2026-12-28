#pragma once
#include <functional>
#include <QString>
class QWidget;
class BrowserDownloads;
QWidget *createBrowserWorkspace(BrowserDownloads *downloads, const QString &reviewedDirectory,
                                std::function<void()> closeBrowser, QWidget *parent);
