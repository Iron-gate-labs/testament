#pragma once

#include "personalstore.h"
#include <QImage>
#include <QWidget>
#include <functional>

class QLabel;
class QListWidget;
class QSlider;

QImage readGalleryImage(const QString &path);

class GalleryWorkspace : public QWidget {
public:
    explicit GalleryWorkspace(QWidget *parent);
    bool importFile(const QString &path,const QString &source = {});
    bool openItem(const QString &id);
    std::function<void(const ResearchReference &)> saveResearch;
private:
    QListWidget *list;
    QLabel *picture, *detail;
    QSlider *zoom;
    QImage selected;
    void showImage();
};
