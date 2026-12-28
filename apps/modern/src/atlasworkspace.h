#pragma once
#include "personalstore.h"
#include "gazetteer.h"
#include <QWidget>
#include <QPainterPath>
#include <functional>

class QComboBox;
class QGraphicsScene;
class QGraphicsView;
class QLineEdit;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

class AtlasWorkspace : public QWidget {
public:
    AtlasWorkspace(QString database, const QString &coastline, QWidget *parent);
    void setScope(const QString &code = {}, int chapter = 0);
    void refresh();
    bool openJourney(const QString &id);
    bool openPlace(const QString &id);
    bool hasPlaces(const QString &book, int chapter) const;
    std::function<void(const QString &, int)> openChapter;
    std::function<void(const AtlasReference &)> openEvidence;
    std::function<void(const ResearchReference &)> saveResearch;
protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;
private:
    QString database, book, summary;
    int chapter = 0;
    QGraphicsScene *scene;
    QGraphicsView *map;
    QListWidget *list;
    QLabel *status;
    QLineEdit *search;
    QPlainTextEdit *detail;
    QComboBox *references, *journey;
    QList<JourneyStop> stops;
    QPushButton *open, *save;
    GazetteerResult result;
    QList<AtlasReference> refs;
    QRectF region;
    QPainterPath coastline, land, lakes, rivers;
    bool autoFit = true;
    void select(int row, bool center);
    void fit();
};
