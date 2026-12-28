#include "atlasworkspace.h"
#include "atlasgeometry.h"
#include "atlasmaps.h"
#include <QFileInfo>
#include <QWheelEvent>
#include <QMenu>

#include <QComboBox>
#include <QMouseEvent>
#include <cmath>
#include <QCheckBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QSignalBlocker>
#include <QScrollBar>
#include <QGraphicsEllipseItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>

namespace {
QPainterPath readCoastline(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 500000) return {};
    const auto json = QJsonDocument::fromJson(file.read(500001)).object();
    if (json.value("version").toString() != "4.1.0") return {};
    QPainterPath geometry;
    qsizetype vertices = 0;
    for (const auto &line : json.value("polylines").toArray()) {
        const auto points = line.toArray();
        if (points.size() < 2 || (vertices += points.size()) > 20000) return {};
        for (int i = 0; i < points.size(); ++i) {
            const auto pair = points.at(i).toArray();
            if (pair.size() != 2 || !pair.at(0).isDouble() || !pair.at(1).isDouble()) return {};
            const auto lon = pair.at(0).toDouble(), lat = pair.at(1).toDouble();
            if (lon < -180 || lon > 180 || lat < -90 || lat > 90) return {};
            if (i == 0) geometry.moveTo(lon, -lat);
            else geometry.lineTo(lon, -lat);
        }
    }
    return geometry;
}
}

AtlasWorkspace::AtlasWorkspace(QString path, const QString &coast, QWidget *parent)
    : QWidget(parent), database(std::move(path)), coastline(readCoastline(coast)) {
    const auto base=QFileInfo(coast).absolutePath()+"/../sources/natural-earth/5.1.2/ne_110m_";
    land=readAtlasGeometry(base+"land.geojson",true);
    lakes=readAtlasGeometry(base+"lakes.geojson",true);
    rivers=readAtlasGeometry(base+"rivers_lake_centerlines.geojson",false);
    auto *frame = new QVBoxLayout(this);
    frame->setContentsMargins(0,0,0,0);
    auto *collections = new QTabWidget;
    frame->addWidget(collections);
    auto *geography = new QWidget;
    collections->addTab(geography,"Geography");
    auto *layout = new QGridLayout(geography);
    layout->setContentsMargins(0, 0, 0, 0);
    search = new QLineEdit;
    search->setMaxLength(120);
    search->setPlaceholderText("Place or alternate name");
    auto *find = new QPushButton("Find places");
    auto *all = new QPushButton("All places");
    auto *zoomIn = new QPushButton("Zoom in");
    auto *zoomOut = new QPushButton("Zoom out");
    auto *reset = new QPushButton("Fit places");
    journey = new QComboBox;
    journey->setAccessibleName("Atlas journey");
    journey->addItem("Places");
    journey->addItem("Paul’s journey to Rome","acts-rome");
    journey->addItem("Paul and Barnabas • Acts 13–14","acts-first");
    journey->addItem("Abram • Genesis 12–13","gen-abram");
    journey->addItem("Jacob • Genesis 28–35","gen-jacob");
    status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    scene = new QGraphicsScene(this);
    scene->setSceneRect(-180, -90, 360, 180);
    map = new QGraphicsView(scene);
    map->setAccessibleName("Offline geography map");
    map->viewport()->setMouseTracking(true);
    map->viewport()->installEventFilter(this);
    map->setBackgroundBrush(QColor("#b8cace"));
    map->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    map->setRenderHint(QPainter::Antialiasing);
    map->setDragMode(QGraphicsView::ScrollHandDrag);
    list = new QListWidget;
    list->setAccessibleName("Atlas places");
    detail = new QPlainTextEdit;
    detail->setReadOnly(true);
    references = new QComboBox;
    references->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    references->setAccessibleName("Publisher Scripture references");
    open = new QPushButton("Open Scripture chapter");
    layout->addWidget(search, 0, 0, 1, 3);
    layout->addWidget(find, 0, 3);
    layout->addWidget(all, 0, 4);
    layout->addWidget(status, 1, 0, 1, 5);
    layout->addWidget(list, 2, 0, 2, 1);
    layout->addWidget(map, 2, 1, 2, 3);
    layout->addWidget(detail, 2, 4, 2, 1);
    layout->addWidget(zoomIn, 4, 0);
    layout->addWidget(zoomOut, 4, 1);
    layout->addWidget(reset, 4, 2);
    layout->addWidget(references, 4, 3);
    layout->addWidget(open, 4, 4);
    save = new QPushButton("Save place to Study");
    save->setEnabled(false);
    auto *saveRow=new QHBoxLayout;
    saveRow->setContentsMargins(0,0,0,0);
    saveRow->addWidget(save);
    layout->addLayout(saveRow,5,3,1,2);
    auto *gridVisible = new QCheckBox("Show grid");
    gridVisible->setChecked(true);
    layout->addWidget(gridVisible, 5, 0);
    layout->addWidget(journey, 5, 2);
    connect(journey, &QComboBox::currentIndexChanged, this, [this, find](int index) {
        search->setEnabled(index == 0);
        find->setEnabled(index == 0);
        refresh();
    });
    auto *layers = new QPushButton("Layers");
    auto *layerMenu = new QMenu(layers);
    layers->setMenu(layerMenu);
    layout->addWidget(layers,5,1);
    for (const auto &layer : {qMakePair(QString("basemap"),QString("Land and coast")),
                              qMakePair(QString("water"),QString("Rivers and lakes")),
                              qMakePair(QString("places"),QString("Location markers")),
                              qMakePair(QString("sequence"),QString("Journey sequence connectors"))}) {
        auto *control=layerMenu->addAction(layer.second);
        control->setCheckable(true);
        control->setObjectName(layer.first);
        control->setChecked(true);
        connect(control,&QAction::toggled,this,[this,id=layer.first](bool visible) {
            for (auto *item : scene->items()) if (item->data(1)==id) item->setVisible(visible);
        });
    }
    auto *saveJourney=new QPushButton("Save journey");
    saveJourney->setEnabled(false);
    saveRow->addWidget(saveJourney);
    saveJourney->hide();
    connect(journey,&QComboBox::currentIndexChanged,saveJourney,[saveJourney](int index) { saveJourney->setEnabled(index>0); saveJourney->setVisible(index>0); });
    connect(saveJourney,&QPushButton::clicked,this,[this] {
        if (journey->currentIndex()>0 && saveResearch)
            saveResearch({"Journey",journey->currentData().toString(),journey->currentText(),
                          "Biblical narrative order • publisher locations from OpenBible.info"});
    });
    connect(gridVisible, &QCheckBox::toggled, this, [this](bool shown) {
        for (auto *item : scene->items())
            if (item->data(1).toString() == "grid") item->setVisible(shown);
    });
    gridVisible->setObjectName("atlasGrid");
    connect(save, &QPushButton::clicked, this, [this] {
        const auto row = list->currentRow();
        if (row < 0 || row >= result.places.size() || !saveResearch) return;
        const auto &p = result.places.at(row);
        if (p.id.isEmpty()) return;
        saveResearch({"Atlas", p.id, p.name, result.source + "\n" + result.version + "\n" +
                      p.certainty + "\n" + result.license + "\n" + result.url});
    });
    layout->setColumnStretch(1, 1);
    layout->setColumnStretch(2, 1);
    layout->setColumnStretch(3, 1);
    layout->setRowStretch(2, 1);
    connect(find, &QPushButton::clicked, this, &AtlasWorkspace::refresh);
    connect(search, &QLineEdit::returnPressed, this, &AtlasWorkspace::refresh);
    connect(all, &QPushButton::clicked, this, [this] { setScope(); });
    connect(zoomIn, &QPushButton::clicked, this, [this] {
        autoFit = false;
        if (map->transform().m11() < 12000) map->scale(1.5, 1.5);
    });
    connect(zoomOut, &QPushButton::clicked, this, [this] {
        autoFit = false;
        if (map->transform().m11() > 0.5) map->scale(1 / 1.5, 1 / 1.5);
    });
    connect(reset, &QPushButton::clicked, this, [this] {
        autoFit = false;
        fit();
    });
    for (auto *scrollbar : {map->horizontalScrollBar(), map->verticalScrollBar()})
        connect(scrollbar, &QScrollBar::sliderPressed, this, [this] { autoFit = false; });
    connect(list, &QListWidget::currentRowChanged, this, [this](int row) { select(row, true); });
    connect(scene, &QGraphicsScene::selectionChanged, this, [this] {
        const auto items = scene->selectedItems();
        if (!items.isEmpty()) list->setCurrentRow(items.first()->data(0).toInt());
    });
    connect(references, &QComboBox::currentIndexChanged, this, [this](int row) {
        open->setEnabled(row >= 0 && refs.value(row).chapter > 0);
        open->setText(refs.value(row).firstVerse.isEmpty() ? "Open Scripture chapter" : "Open source verse");
    });
    connect(open, &QPushButton::clicked, this, [this] {
        const auto ref = refs.value(references->currentIndex());
        if (ref.chapter<=0) return;
        if (!ref.firstVerse.isEmpty() && openEvidence) openEvidence(ref);
        else if (openChapter) openChapter(ref.book,ref.chapter);
    });
    // The lifetime of the storage follows the tab container.
    struct Collections : QObject {
        Collections(QObject *parent) : QObject(parent),
            store(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/atlas-maps") {}
        AtlasMaps::Store store;
    };
    auto *storage = new Collections(collections);
    auto render = [this](const AtlasMaps::Plate &plate) {
        return AtlasMaps::paintPlate(plate,database,land,lakes,rivers);
    };
    auto openMapChapter = [this](const QString &book,int chapter) {
        if (openChapter && chapter>0) openChapter(book,chapter);
    };
    collections->addTab(new AtlasMaps::Collection(false,&storage->store,render,openMapChapter),"Historical Maps");
    collections->addTab(new AtlasMaps::Collection(true,&storage->store,render,openMapChapter),"My Maps");
}

void AtlasWorkspace::setScope(const QString &code, int number) {
    book = code;
    chapter = number;
    search->clear();
    if (journey->currentIndex() != 0) journey->setCurrentIndex(0);
    else refresh();
}

void AtlasWorkspace::refresh() {
    list->clear();
    scene->clear();
    detail->clear();
    references->clear();
    open->setEnabled(false);
    save->setEnabled(false);
    region = {};
    stops.clear();
    if (journey->currentIndex() > 0) {
        result = findPlaces(database);
        stops = atlasJourney(database,journey->currentData().toString());
        result.places.clear();
        for (const auto &stop : stops) result.places.append(stop.place);
    } else result = findPlaces(database, search->text().trimmed(), book, chapter);
    if (!result.error.isEmpty() && stops.isEmpty()) { summary = result.error; status->setText(summary); return; }
    QPen grid(QColor("#b8a47e"));
    grid.setCosmetic(true);
    auto addGridLine = [this, &grid](const QLineF &line) {
        auto *item = scene->addLine(line, grid);
        item->setData(1, "grid");
        item->setVisible(findChild<QCheckBox *>("atlasGrid")->isChecked());
    };
    for (int x = -180; x <= 180; x += 10) addGridLine({double(x), -90, double(x), 90});
    for (int y = -90; y <= 90; y += 10) addGridLine({-180, double(y), 180, double(y)});
    const auto addLayer=[this](const QPainterPath &geometry,const QString &layer,const QColor &color,const QBrush &brush,int depth) {
        if (geometry.isEmpty()) return;
        QPen pen(color);
        pen.setCosmetic(true);
        auto *item=scene->addPath(geometry,pen,brush);
        item->setData(1,layer);
        item->setZValue(depth);
        item->setVisible(findChild<QAction *>(layer)->isChecked());
    };
    if (land.isEmpty()) addLayer(coastline,"basemap","#77623c",Qt::NoBrush,-3);
    else addLayer(land,"basemap","#77623c",QBrush(QColor("#ead8ab")),-3);
    addLayer(lakes,"water","#718c99",QBrush(QColor("#b8cace")),-2);
    addLayer(rivers,"water","#718c99",Qt::NoBrush,-1);
    QPen connector(QColor("#845b3d"),1,Qt::DashLine);
    connector.setCosmetic(true);
    for (int i=1;i<stops.size();++i) {
        const auto &from=stops.at(i-1).place;
        const auto &to=stops.at(i).place;
        if (!from.hasPoint || !to.hasPoint || from.id==to.id) continue;
        auto *line=scene->addLine(from.longitude,-from.latitude,to.longitude,-to.latitude,connector);
        line->setData(1,"sequence");
        line->setVisible(findChild<QAction *>("sequence")->isChecked());
        line->setToolTip("Connection between adjacent mapped stops in narrative order");
    }
    for (int i = 0; i < result.places.size(); ++i) {
        const auto &p = result.places.at(i);
        list->addItem(stops.isEmpty() ? p.name : QString("%1. %2").arg(i + 1).arg(p.name));
        if (!p.hasPoint) continue;
        const QColor color = p.certainty.startsWith("Uncertain") ? QColor("#985137") : QColor("#685121");
        auto *marker = scene->addEllipse(-4, -4, 8, 8, QPen(QColor("#3b2414")), QBrush(color));
        marker->setFlag(QGraphicsItem::ItemIgnoresTransformations);
        marker->setFlag(QGraphicsItem::ItemIsSelectable);
        marker->setPos(p.longitude, -p.latitude);
        marker->setData(0, i);
        marker->setData(1,"places");
        marker->setVisible(findChild<QAction *>("places")->isChecked());
        marker->setToolTip(p.name.toHtmlEscaped());
        region = region.united(QRectF(p.longitude - 0.1, -p.latitude - 0.1, 0.2, 0.2));
    }
    summary = QString("%1 places%2 • 10° grid • publisher point estimates%3")
                    .arg(result.places.size()).arg(book.isEmpty() ? QString{} : " for the selected chapter")
                    .arg(coastline.isEmpty() ? QString{} : " • modern coast: Natural Earth");
    if (!stops.isEmpty()) {
        summary = journey->currentText() + " • selected narrative order • gazetteer estimates only. Dashed connectors show order. Unmapped stops remain listed.";
    }
    status->setText(summary);
    autoFit = true;
    QTimer::singleShot(0, this, [this] {
        if (!autoFit) return;
        if (stops.isEmpty() && book.isEmpty() && search->text().trimmed().isEmpty())
            map->fitInView(QRectF(16, -45, 39, 25), Qt::KeepAspectRatio);
        else fit();
    });
    if (list->count()) {
        QSignalBlocker blocker(list);
        list->setCurrentRow(0);
        select(0, false);
    }
}

void AtlasWorkspace::fit() {
    const QRectF bounds = region.isEmpty() ? QRectF(20, -42, 28, 19) : region.adjusted(-1, -1, 1, 1);
    map->fitInView(bounds, Qt::KeepAspectRatio);
}

void AtlasWorkspace::select(int row, bool center) {
    references->clear();
    open->setEnabled(false);
    save->setEnabled(row >= 0 && row < result.places.size());
    if (row < 0 || row >= result.places.size()) { detail->clear(); return; }
    const auto &p = result.places.at(row);
    detail->setPlainText(p.name + "\n" + p.alternate + "\n" + p.certainty +
        "\nPublisher coordinates • " + p.coordinates + "\n" + p.note +
        "\n\n" + result.source + "\n" + result.version + "\n" + result.license +
        " • https://creativecommons.org/licenses/by/4.0/\n" + result.url +
        "\n\nPublisher references use ESV labels. Chapter navigation opens the installed edition.");
    if (center && p.hasPoint) {
        autoFit = false;
        map->centerOn(p.longitude, -p.latitude);
    }
    if (!stops.isEmpty()) {
        const auto &stop = stops.at(row);
        detail->appendPlainText("\nNarrative evidence • " + stop.evidence.label + " • " + stop.role);
        refs = {stop.evidence};
    } else refs = placeReferences(database, p.id);
    for (const auto &reference : refs) references->addItem(reference.label);
}

void AtlasWorkspace::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (autoFit) QTimer::singleShot(0, this, [this] {
        if (!autoFit || !isVisible()) return;
        if (stops.isEmpty() && book.isEmpty() && search->text().trimmed().isEmpty())
            map->fitInView(QRectF(16, -45, 39, 25), Qt::KeepAspectRatio);
        else fit();
    });
}

bool AtlasWorkspace::openJourney(const QString &id) {
    const auto index=journey->findData(id);
    if (index<=0) return false;
    if (journey->currentIndex()!=index) journey->setCurrentIndex(index);
    return !stops.isEmpty();
}

bool AtlasWorkspace::openPlace(const QString &id) {
    for (int row = 0; row < result.places.size(); ++row) {
        if (result.places.at(row).id != id) continue;
        list->setCurrentRow(row);
        list->scrollToItem(list->currentItem());
        return true;
    }
    return false;
}

bool AtlasWorkspace::hasPlaces(const QString &code, int number) const {
    return !findPlaces(database, {}, code, number).places.isEmpty();
}

bool AtlasWorkspace::eventFilter(QObject *object, QEvent *event) {
    if (object != map->viewport() || result.error.size()) return QWidget::eventFilter(object,event);
    if (event->type() == QEvent::Wheel) {
        const auto delta=static_cast<QWheelEvent *>(event)->angleDelta().y();
        const auto scale=map->transform().m11();
        if (delta && ((delta>0 && scale<12000) || (delta<0 && scale>0.5))) {
            autoFit=false;
            const auto factor=delta>0 ? 1.2 : 1/1.2;
            map->scale(factor,factor);
        }
        return true;
    }
    if (event->type() == QEvent::MouseMove) {
        const auto point = map->mapToScene(static_cast<QMouseEvent *>(event)->position().toPoint());
        if (map->sceneRect().contains(point)) {
            const double scale = qAbs(map->mapToScene(QPoint(100,0)).x() - map->mapToScene(QPoint()).x());
            const double km = 111.2 * scale * std::cos(-point.y() * 0.0174532925199433);
            status->setText(QString("Cursor %1°, %2° • ≈ %3 km / 100 px")
                            .arg(-point.y(),0,'f',3).arg(point.x(),0,'f',3).arg(km,0,'f',1));
        }
    } else if (event->type() == QEvent::Leave) status->setText(summary);
    return QWidget::eventFilter(object,event);
}
