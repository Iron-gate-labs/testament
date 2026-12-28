#pragma once
#include <QLabel>
#include <QIcon>
#include <QPixmap>
#include <QStatusBar>

class CathedralHeader final : public QLabel {
public:
    explicit CathedralHeader(QWidget *parent = nullptr);
    void setArchitecture(bool enabled, int columnWidth);
protected:
    void paintEvent(QPaintEvent *event) override;
private:
    QPixmap golgotha, city, wood, frame;
    bool connectedArchitecture = false;
    int muralWidth = 0;
};

class CathedralRail final : public QWidget {
public:
    explicit CathedralRail(QWidget *parent = nullptr);
protected:
    void paintEvent(QPaintEvent *event) override;
};

class CathedralArchitecturePanel final : public QWidget {
public:
    enum class Part { Navigation, Workspace };
    explicit CathedralArchitecturePanel(Part part, QWidget *parent = nullptr);
    void setArchitecture(bool enabled, qreal scale);
protected:
    void paintEvent(QPaintEvent *event) override;
private:
    Part part;
    bool connectedArchitecture = false;
    qreal artworkScale = 1;
};

class CathedralStatusBar final : public QStatusBar {
public:
    using QStatusBar::QStatusBar;
    void setArchitecture(bool enabled, int columnWidth, int footerHeight);
protected:
    void paintEvent(QPaintEvent *event) override;
private:
    bool connectedArchitecture = false;
    int muralWidth = 0;
};

class CathedralHeading final : public QLabel {
public:
    explicit CathedralHeading(QWidget *parent = nullptr);
    void setIlluminated(bool value);
protected:
    void paintEvent(QPaintEvent *event) override;
private:
    bool illuminated = false;
    QPixmap parchment, frame, scripture, study, research;
};

QIcon cathedralIcon(const QString &destination);

void paintCathedralFrame(QPainter &painter, const QRect &bounds);
