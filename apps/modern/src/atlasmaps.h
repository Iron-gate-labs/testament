#pragma once

#include "atlasgeometry.h"
#include "gazetteer.h"

#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDir>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QImageReader>
#include <QLabel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QShortcut>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTabWidget>
#include <QUuid>
#include <QVBoxLayout>
#include <QBuffer>
#include <functional>

namespace AtlasMaps {

constexpr qint64 MaxBytes = 16 * 1024 * 1024;
constexpr qint64 MaxPixels = 12000000;

enum Field { Title, Description, Period, Creator, Published, Source, License, Scripture, FieldCount };
inline const QStringList FieldNames{"Title","Description","Historical period","Creator","Publication date",
                                    "Source","License and attribution","Scripture references"};

inline QImage decode(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.size() > MaxBytes) return {};
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly)) return {};
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    const auto format = reader.format();
    if (format != "png" && format != "jpeg") return {};
    const auto size = reader.size();
    if (!size.isValid() || qint64(size.width()) * size.height() > MaxPixels) return {};
    reader.setAutoTransform(true);
    return reader.read();
}

struct Plate {
    QString id;
    QStringList metadata;
};

inline const QList<Plate> Plates{
    {"gen-abram", {"Abram and the land of Canaan", "Modern historical reconstruction of selected narrative stops. Modern geography for orientation. Unmapped or uncertain places remain in the gazetteer.",
                   "Patriarchal narratives · Old Testament", "Testament", "2026-12-03",
                   "OpenBible.info Bible Geocoding (2007) and Natural Earth 1:110m (5.1.2)",
                   "OpenBible.info CC BY 4.0, adapted. Made with Natural Earth, public domain.", "GEN 12; GEN 13"}},
    {"acts-first", {"Paul and Barnabas", "Modern historical reconstruction of selected Acts stops. Numbered markers indicate first appearance in this reading sequence. No ancient route or shoreline is inferred.",
                    "First century · New Testament", "Testament", "2026-12-03",
                    "OpenBible.info Bible Geocoding (2007) and Natural Earth 1:110m (5.1.2)",
                    "OpenBible.info CC BY 4.0, adapted. Made with Natural Earth, public domain.", "ACT 13; ACT 14"}}
};

inline QImage paintPlate(const Plate &plate, const QString &database, const QPainterPath &land,
                         const QPainterPath &lakes, const QPainterPath &rivers)
{
    if (land.isEmpty()) return {};
    const bool abram = plate.id == "gen-abram";
    const QRectF region = abram ? QRectF(27,-39,17,12) : QRectF(24,-41,15,11);
    QImage image(1200, 900, QImage::Format_RGB32);
    image.fill(QColor("#f1e3ba"));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QColor("#35271b"));
    auto font = painter.font();
    font.setPixelSize(36);
    font.setBold(true);
    painter.setFont(font);
    painter.drawText(32,55,plate.metadata.at(Title));
    font.setPixelSize(19);
    font.setBold(false);
    painter.setFont(font);
    painter.drawText(32,86,"Modern historical reconstruction · selected narrative stops");
    const QRectF viewport(32,106,1136,700);
    painter.fillRect(viewport,QColor("#adc8d2"));
    QTransform projection;
    projection.translate(viewport.x(),viewport.y());
    projection.scale(viewport.width()/region.width(),viewport.height()/region.height());
    projection.translate(-region.x(),-region.y());
    painter.save();
    painter.setClipRect(viewport);
    painter.setPen(QPen(QColor("#82603d"),1));
    painter.setBrush(QColor("#e7d5a3"));
    painter.drawPath(projection.map(land));
    painter.setPen(QPen(QColor("#607984"),1));
    painter.setBrush(QColor("#adc8d2"));
    painter.drawPath(projection.map(lakes));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(projection.map(rivers));
    QSet<QString> plotted;
    const auto stops = atlasJourney(database,plate.id);
    for (qsizetype i=0; i<stops.size(); ++i) {
        const auto &place=stops.at(i).place;
        const QPointF coordinate(place.longitude,-place.latitude);
        if (!place.hasPoint || !region.contains(coordinate) || plotted.contains(place.id)) continue;
        plotted.insert(place.id);
        const QPointF point=projection.map(coordinate);
        painter.setPen(QPen(QColor("#3e2b1d"),2));
        painter.setBrush(QColor("#b77946"));
        painter.drawEllipse(point,11,11);
        painter.setPen(Qt::white);
        painter.drawText(QRectF(point-QPointF(11,11),QSizeF(22,22)),Qt::AlignCenter,QString::number(i+1));
        painter.setPen(QColor("#312519"));
        painter.drawText(point+QPointF(15,-5),place.name);
    }
    painter.restore();
    painter.setPen(QColor("#35271b"));
    painter.drawText(32,840,"Only pinned point estimates shown · Numbers follow the reading sequence");
    painter.drawText(32,873,plate.metadata.at(License));
    return image;
}

class Store final {
public:
    explicit Store(const QString &directory)
        : connection(QUuid::createUuid().toString()), db(QSqlDatabase::addDatabase("QSQLITE",connection))
    {
        if (directory.isEmpty() || !QDir().mkpath(directory) || QFileInfo(directory).canonicalFilePath()!=directory) return;
        const auto path=QDir(directory).filePath("maps.sqlite");
        if (QFileInfo(path).isSymLink()) return;
        db.setDatabaseName(path);
        if (!db.open()) return;
        QSqlQuery query(db);
        if (!query.exec("PRAGMA user_version") || !query.next()) return;
        const int version=query.value(0).toInt();
        query.finish();
        if (version==1) { ready=true; return; }
        if (version!=0 || !db.transaction()) return;
        ready=query.exec("CREATE TABLE maps (digest TEXT PRIMARY KEY, title TEXT NOT NULL, description TEXT NOT NULL, "
                         "period TEXT NOT NULL, creator TEXT NOT NULL, published TEXT NOT NULL, source TEXT NOT NULL, "
                         "license TEXT NOT NULL, scripture TEXT NOT NULL, image BLOB NOT NULL)") &&
              query.exec("PRAGMA user_version=1") && db.commit();
        if (!ready) db.rollback();
    }
    ~Store() {
        db.close();
        db=QSqlDatabase();
        QSqlDatabase::removeDatabase(connection);
    }
    bool available() const { return ready; }
    QList<Plate> entries() {
        QList<Plate> rows;
        QSqlQuery query(db);
        if (!ready || !query.exec("SELECT digest,title,description,period,creator,published,source,license,scripture "
                                  "FROM maps ORDER BY title COLLATE NOCASE,digest LIMIT 128")) return rows;
        while (query.next()) {
            Plate plate{query.value(0).toString(),{}};
            for (int i=0;i<FieldCount;++i) plate.metadata.append(query.value(i+1).toString());
            rows.append(plate);
        }
        return rows;
    }
    QString add(const QByteArray &bytes,const QStringList &metadata) {
        if (!ready) return "Map storage is unavailable.";
        if (metadata.size()!=FieldCount || metadata.at(Title).trimmed().isEmpty()) return "Enter a map title.";
        for (const auto &field:metadata) if (field.size()>512) return "A metadata field is too long.";
        if (decode(bytes).isNull()) return "Choose a valid PNG or JPEG within the image limits.";
        const auto digest=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
        QSqlQuery query(db);
        query.prepare("SELECT 1 FROM maps WHERE digest=?");
        query.addBindValue(digest);
        if (!query.exec()) return "Could not read the map catalog.";
        if (query.next()) return "This image is already in My Maps (exact file match).";
        query.prepare("INSERT INTO maps SELECT ?,?,?,?,?,?,?,?,?,? WHERE (SELECT count(*) FROM maps)<128");
        query.addBindValue(digest);
        for (const auto &field:metadata) query.addBindValue(field);
        query.addBindValue(bytes);
        if (!query.exec() || query.numRowsAffected()!=1) return "Could not save the map. Check storage or the 128-map limit.";
        return {};
    }
    QString importCollection(const QString &path) {
        if (!ready) return "Map storage is unavailable.";
        QFile manifest(path);
        const QFileInfo info(path);
        if (!info.isFile() || info.isSymLink() || !manifest.open(QIODevice::ReadOnly) || manifest.size()>65536)
            return "Choose a readable collection manifest.";
        const auto json=QJsonDocument::fromJson(manifest.read(65537)).object();
        const auto items=json.value("items").toArray();
        if (json.value("format")!="testament-atlas-collection-v1" || items.isEmpty() || items.size()>16)
            return "Unrecognized collection or too many maps.";
        const auto root=QFileInfo(path).canonicalPath();
        if (!db.transaction()) return "Could not begin the collection import.";
        const QRegularExpression imageName("^images/[0-9]{8,10}\\.jpg$");
        for (const auto &item:items) {
            const auto map=item.toObject();
            const auto fileName=map.value("image").toString();
            const auto absolute=QDir(root).filePath(fileName);
            const QFileInfo fileInfo(absolute);
            QFile imageFile(absolute);
            QString problem;
            if (!imageName.match(fileName).hasMatch() || !fileInfo.isFile() ||
                fileInfo.canonicalFilePath()!=absolute || !imageFile.open(QIODevice::ReadOnly) ||
                imageFile.size()>MaxBytes) {
                problem="A collection image is missing, unsafe or too large.";
            } else {
                const auto bytes=imageFile.read(MaxBytes+1);
                const auto digest=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex();
                if (bytes.size()>MaxBytes || digest!=map.value("sha256").toString().toLatin1()) {
                    problem="A collection image failed checksum verification.";
                } else {
                    QStringList metadata;
                    for (const auto &name:{"title","description","period","creator","published","source","license","scripture"})
                        metadata.append(map.value(name).toString());
                    problem=add(bytes,metadata);
                }
            }
            if (!problem.isEmpty()) { db.rollback(); return problem; }
        }
        if (!db.commit()) { db.rollback(); return "Could not commit the map collection."; }
        return {};
    }
    QImage image(const QString &digest) {
        QSqlQuery query(db);
        query.prepare("SELECT image FROM maps WHERE digest=? AND length(image)<=?");
        query.addBindValue(digest);
        query.addBindValue(MaxBytes);
        if (!ready || !query.exec() || !query.next()) return {};
        return decode(query.value(0).toByteArray());
    }
private:
    QString connection;
    QSqlDatabase db;
    bool ready=false;
};

class Collection final : public QWidget {
public:
    Collection(bool personal, Store *store, std::function<QImage(const Plate &)> render,
               std::function<void(const QString &,int)> open, QWidget *parent=nullptr) : QWidget(parent)
    {
        auto *layout=new QVBoxLayout(this);
        auto *search=new QLineEdit;
        search->setPlaceholderText("Search titles, periods, regions or creators");
        search->setAccessibleName("Search maps");
        layout->addWidget(search);
        auto *body=new QHBoxLayout;
        auto *list=new QListWidget;
        list->setAccessibleName(personal ? "My Maps" : "Historical Maps");
        list->setMaximumWidth(240);
        body->addWidget(list,1);
        auto *scene=new QGraphicsScene(this);
        auto *view=new QGraphicsView(scene);
        view->setAccessibleName("Map image");
        view->setDragMode(QGraphicsView::ScrollHandDrag);
        view->setRenderHint(QPainter::SmoothPixmapTransform);
        view->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
        auto *imagePane=new QVBoxLayout;
        imagePane->addWidget(view,1);
        body->addLayout(imagePane,4);
        layout->addLayout(body,1);
        auto *controls=new QHBoxLayout;
        auto *zoomIn=new QPushButton("Zoom in");
        auto *zoomOut=new QPushButton("Zoom out");
        auto *fit=new QPushButton("Fit map");
        auto *full=new QPushButton("Full screen");
        full->setToolTip("Open map full screen. Press Escape to return.");
        auto *import=new QPushButton("Import map or collection…");
        if (personal) controls->addWidget(import);
        else import->hide();
        for (auto *control:{zoomIn,zoomOut,fit,full}) controls->addWidget(control);
        layout->addLayout(controls);
        auto *details=new QPlainTextEdit;
        details->setAccessibleName("Map metadata and attribution");
        details->setReadOnly(true);
        details->setMaximumHeight(108);
        layout->addWidget(details);
        auto *links=new QComboBox;
        links->setAccessibleName("Related Scripture");
        auto *read=new QPushButton("Open Scripture");
        auto *referenceRow=new QHBoxLayout;
        referenceRow->addWidget(links,1);
        referenceRow->addWidget(read);
        layout->addLayout(referenceRow);
        auto *dialog=new QDialog(this);
        dialog->setWindowTitle("Atlas map");
        auto *dialogLayout=new QVBoxLayout(dialog);
        auto *leave=new QPushButton("Exit full screen");
        dialogLayout->addWidget(leave,0,Qt::AlignRight);
        auto *image=scene->addPixmap({});
        auto fitView=[=] { if (!image->pixmap().isNull()) view->fitInView(image,Qt::KeepAspectRatio); };
        auto zoom=[=](double factor) {
            const double next=view->transform().m11()*factor;
            if (next>=0.025 && next<=24) view->scale(factor,factor);
        };
        connect(zoomIn,&QPushButton::clicked,this,[=]{zoom(1.25);});
        connect(zoomOut,&QPushButton::clicked,this,[=]{zoom(.8);});
        connect(fit,&QPushButton::clicked,this,fitView);
        connect(full,&QPushButton::clicked,this,[=]{
            if (image->pixmap().isNull()) return;
            dialogLayout->insertWidget(0,view,1);
            dialog->showFullScreen();
            view->show();
            view->setFocus();
        });
        connect(leave,&QPushButton::clicked,dialog,&QDialog::reject);
        connect(dialog,&QDialog::finished,this,[=]{imagePane->addWidget(view,1); view->show(); view->setFocus();});
        auto *plus=new QShortcut(QKeySequence(Qt::Key_Plus),view);
        auto *minus=new QShortcut(QKeySequence(Qt::Key_Minus),view);
        plus->setContext(Qt::WidgetShortcut);
        minus->setContext(Qt::WidgetShortcut);
        connect(plus,&QShortcut::activated,this,[=]{zoom(1.25);});
        connect(minus,&QShortcut::activated,this,[=]{zoom(.8);});
        connect(read,&QPushButton::clicked,this,[=]{
            const auto parts=links->currentData().toString().split(' ');
            if (parts.size()==2) open(parts.at(0),parts.at(1).toInt());
        });
        connect(list,&QListWidget::currentRowChanged,this,[=](int index){
            const bool selected=index>=0 && index<visible.size();
            const auto plate=selected ? visible.at(index) : Plate{};
            const auto pixels=selected ? (personal ? store->image(plate.id) : render(plate)) : QImage{};
            image->setPixmap(QPixmap::fromImage(pixels));
            scene->setSceneRect(image->boundingRect());
            links->clear();
            QStringList text;
            if (selected) {
                for (int i=0;i<FieldCount;++i)
                    if (!plate.metadata.at(i).isEmpty()) text.append(FieldNames.at(i)+": "+plate.metadata.at(i));
                static const QRegularExpression chapter("^([1-3A-Z][A-Z0-9]{2}) ([1-9][0-9]{0,2})$");
                for (const auto &value:plate.metadata.at(Scripture).split(';')) {
                    const auto normalized=value.trimmed().toUpper();
                    if (chapter.match(normalized).hasMatch()) links->addItem(normalized,normalized);
                }
                if (pixels.isNull()) text.prepend("Map image unavailable.");
            } else if (personal && !store->available()) text.append("Map storage unavailable.");
            details->setPlainText(text.join('\n'));
            read->setEnabled(links->count()>0);
            for (auto *control:{zoomIn,zoomOut,fit,full}) control->setEnabled(!pixels.isNull());
            fitView();
        });
        auto refresh=[=]{
            const auto filter=search->text().trimmed();
            list->clear();
            visible.clear();
            for (const auto &plate:personal ? store->entries() : Plates) {
                if (!filter.isEmpty() &&
                    !plate.metadata.mid(Title,5).join(' ').contains(filter,Qt::CaseInsensitive)) continue;
                visible.append(plate);
                list->addItem(plate.metadata.at(Title));
            }
            list->setCurrentRow(visible.isEmpty() ? -1 : 0);
        };
        connect(search,&QLineEdit::textChanged,this,refresh);
        import->setEnabled(store->available());
        connect(import,&QPushButton::clicked,this,[=] {
            const auto path=QFileDialog::getOpenFileName(this,"Import map or collection",{},
                "Atlas files (*.png *.jpg *.jpeg *.json)");
            if (path.endsWith(".json",Qt::CaseInsensitive)) {
                const auto error=store->importCollection(path);
                if (!error.isEmpty()) QMessageBox::warning(this,"Import collection",error);
                else { search->clear(); refresh(); }
                return;
            }
            if (path.isEmpty()) return;
            const QFileInfo info(path);
            QFile input(path);
            if (!info.isFile() || info.isSymLink() || !input.open(QIODevice::ReadOnly) || input.size()>MaxBytes) {
                QMessageBox::warning(this,"Import map","Choose a regular image file no larger than 16 MiB.");
                return;
            }
            const auto bytes=input.read(MaxBytes+1);
            if (decode(bytes).isNull()) {
                QMessageBox::warning(this,"Import map","Choose a readable PNG or JPEG no larger than 12 megapixels.");
                return;
            }
            QDialog form(this);
            form.setWindowTitle("Map details");
            QFormLayout fields(&form);
            QList<QLineEdit *> editors;
            for (const auto &label:FieldNames) {
                auto *editor=new QLineEdit;
                editor->setMaxLength(512);
                fields.addRow(label,editor);
                editors.append(editor);
            }
            editors.at(Title)->setText(info.completeBaseName().left(512));
            editors.at(Scripture)->setPlaceholderText("GEN 12; ACT 13");
            QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
            fields.addRow(&buttons);
            connect(&buttons,&QDialogButtonBox::accepted,&form,&QDialog::accept);
            connect(&buttons,&QDialogButtonBox::rejected,&form,&QDialog::reject);
            if (form.exec()!=QDialog::Accepted) return;
            QStringList metadata;
            for (auto *editor:editors) metadata.append(editor->text().trimmed());
            const auto error=store->add(bytes,metadata);
            if (!error.isEmpty()) { QMessageBox::warning(this,"Import map",error); return; }
            search->clear();
            refresh();
        });
        if (personal && !store->available()) details->setPlainText("Map storage unavailable.");
        for (auto *control:{zoomIn,zoomOut,fit,full,read}) control->setEnabled(false);
        refresh();
    }
private:
    QList<Plate> visible;
};
}
