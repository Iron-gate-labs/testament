#pragma once

#include <QFrame>
#include <QIcon>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QToolButton>

class QPainter;

namespace CathedralSkin {
bool active(const QWidget *widget);
const QPixmap &architecture();
QPixmap trimTransparent(const QPixmap &art);
void drawCover(QPainter &painter, const QRect &target, const QPixmap &image, Qt::Alignment alignment = Qt::AlignCenter);
constexpr int ornamentDepth = 7;
void surface(QPainter &painter, const QRect &bounds, bool paper);
void panel(QPainter &painter, const QRect &bounds, bool paper);
QIcon icon(const QString &name);
}

class CathedralPanel final : public QFrame {
public:
    explicit CathedralPanel(bool paper = false, QWidget *parent = nullptr);
protected:
    void paintEvent(QPaintEvent *event) override;
private:
    bool paper;
};

class CathedralButton final : public QPushButton {
public:
    using QPushButton::QPushButton;
    QSize minimumSizeHint() const override;
protected:
    void paintEvent(QPaintEvent *event) override;
};

class CathedralNavButton final : public QToolButton {
public:
    using QToolButton::QToolButton;
protected:
    void paintEvent(QPaintEvent *event) override;
};

class LibraryTabs final : public QTabWidget {
public:
    explicit LibraryTabs(QWidget *parent = nullptr);
};

class LibraryRows final : public QStyledItemDelegate {
public:
    explicit LibraryRows(bool resources, QObject *parent = nullptr);
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
private:
    bool resources;
};

class LibraryTitle final : public QWidget {
public:
    explicit LibraryTitle(QWidget *parent = nullptr);
protected:
    void paintEvent(QPaintEvent *event) override;
};
