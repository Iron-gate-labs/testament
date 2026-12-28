#include "galleryworkspace.h"

#include <QBuffer>
#include <QXmlStreamReader>
#include <QSet>
#include <QCryptographicHash>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImageReader>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QVBoxLayout>

namespace {
constexpr qint64 maxFileSize = 16 * 1024 * 1024;
constexpr int maxRecords = 200;
bool safeSvg(const QByteArray &bytes) {
    if (bytes.size() > 96 * 1024) return false;
    const QSet<QString> elements{"svg","g","path","rect","circle","ellipse","line","polyline","polygon"};
    const QSet<QString> fields{"viewBox","width","height","x","y","cx","cy","x1","x2","y1","y2",
        "rx","ry","r","d","points","fill","stroke","stroke-width","opacity","fill-opacity","stroke-opacity",
        "fill-rule","stroke-linecap","stroke-linejoin","transform"};
    QXmlStreamReader xml(bytes);
    int depth = 0, count = 0;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference ||
            token == QXmlStreamReader::ProcessingInstruction) return false;
        if (xml.isCharacters() && !xml.isWhitespace()) return false;
        if (xml.isEndElement()) --depth;
        if (!xml.isStartElement()) continue;
        if (++depth > 20 || ++count > 512 || xml.namespaceUri() != u"http://www.w3.org/2000/svg" ||
            !elements.contains(xml.name().toString()) || (count == 1 && xml.name() != u"svg"))
            return false;
        for (const auto &attribute : xml.attributes()) {
            const auto value = attribute.value();
            if (!attribute.namespaceUri().isEmpty() || !fields.contains(attribute.name().toString()) ||
                value.size() > 8192 || value.contains(u"url", Qt::CaseInsensitive) ||
                value.contains(u':') || value.contains(u'&')) return false;
        }
    }
    return !xml.hasError() && count > 0 && depth == 0;
}

}

QImage readGalleryImage(const QString &path) {
    const QFileInfo info(path);
    if (!info.isAbsolute() || !info.isFile() || info.size() > maxFileSize) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    auto bytes = file.read(maxFileSize + 1);
    if (bytes.size() > maxFileSize) return {};
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    const auto format = reader.format();
    if (format == "svg") { if (!safeSvg(bytes)) return {}; }
    else if (format != "png" && format != "jpeg" && format != "gif" && format != "webp" && format != "tiff") return {};
    const auto size = reader.size();
    if (!size.isValid() || qint64(size.width()) * size.height() > 12000000 ||
        size.width() > 6000 || size.height() > 6000) return {};
    reader.setAutoTransform(true);
    return reader.read();
}

GalleryWorkspace::GalleryWorkspace(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    auto *toolbar = new QHBoxLayout;
    auto *add = new QPushButton("Import local artwork…");
    auto *favorite = new QPushButton("Favorite");
    favorite->setCheckable(true);
    auto *save = new QPushButton("Save to Study");
    auto *search = new QLineEdit;
    search->setPlaceholderText("Search local artwork");
    for (auto *control : {static_cast<QWidget *>(add), static_cast<QWidget *>(favorite),
                          static_cast<QWidget *>(save), static_cast<QWidget *>(search)})
        toolbar->addWidget(control);
    layout->addLayout(toolbar);
    list = new QListWidget;
    list->setAccessibleName("Local artwork catalog");
    list->setMaximumHeight(120);
    list->setViewMode(QListView::IconMode);
    list->setResizeMode(QListView::Adjust);
    list->setMovement(QListView::Static);
    layout->addWidget(list);
    detail = new QLabel("Import local artwork to start your gallery.");
    detail->setWordWrap(true);
    detail->setTextFormat(Qt::PlainText);
    layout->addWidget(detail);
    auto *scroll = new QScrollArea;
    picture = new QLabel;
    picture->setAlignment(Qt::AlignCenter);
    scroll->setAlignment(Qt::AlignCenter);
    scroll->setWidget(picture);
    layout->addWidget(scroll, 1);
    zoom = new QSlider(Qt::Horizontal);
    zoom->setRange(10, 100);
    zoom->setValue(35);
    zoom->setAccessibleName("Artwork zoom");
    layout->addWidget(zoom);

    const auto addRow = [this](const QVariantMap &record, const QImage &image) {
        auto *item = new QListWidgetItem(record.value("title").toString(), list);
        item->setData(Qt::UserRole, record);
        if (!image.isNull()) item->setIcon(QPixmap::fromImage(image.scaled(96, 80, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        return item;
    };
    list->setIconSize(QSize(96, 80));
    const auto records = QSettings().value("gallery/catalog").toMap();
    int loaded = 0;
    for (const auto &value : records) {
        if (loaded++ >= maxRecords) break;
        addRow(value.toMap(), {});
    }
    favorite->setEnabled(false);
    save->setEnabled(false);
    connect(list, &QListWidget::currentItemChanged, this, [=](QListWidgetItem *item) {
        const auto record = item ? item->data(Qt::UserRole).toMap() : QVariantMap{};
        favorite->setEnabled(item);
        save->setEnabled(item);
        favorite->setChecked(record.value("favorite").toBool());
        selected = item ? readGalleryImage(record.value("path").toString()) : QImage{};
        if (item && !selected.isNull())
            item->setIcon(QPixmap::fromImage(selected.scaled(96, 80, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        detail->setText(!item ? "Import local artwork to start your gallery." :
            record.value("title").toString() + " • " + record.value("credit").toString() +
            (record.value("approval").toString()=="pending" ? QString(" • Approval pending") : QString{}) +
            (selected.isNull() ? "\nImage unavailable. The catalog reference is retained." : ""));
        showImage();
    });
    connect(zoom, &QSlider::valueChanged, this, &GalleryWorkspace::showImage);
    connect(search, &QLineEdit::textChanged, this, [this](const QString &query) {
        for (int i = 0; i < list->count(); ++i) {
            auto *item = list->item(i);
            item->setHidden(!item->text().contains(query, Qt::CaseInsensitive) &&
                            !item->data(Qt::UserRole).toMap().value("credit").toString().contains(query, Qt::CaseInsensitive));
        }
    });
    connect(add, &QPushButton::clicked, this, [=] {
        const auto path = QFileDialog::getOpenFileName(this, "Select artwork", {}, "Images (*.png *.jpg *.jpeg *.gif *.webp *.tif *.tiff *.svg)");
        if (importFile(path)) search->clear();
    });
    connect(favorite, &QPushButton::clicked, this, [=](bool enabled) {
        auto *item = list->currentItem();
        if (!item) return;
        auto record = item->data(Qt::UserRole).toMap();
        record["favorite"] = enabled;
        item->setData(Qt::UserRole, record);
        auto records = QSettings().value("gallery/catalog").toMap();
        records.insert(record.value("id").toString(), record);
        QSettings().setValue("gallery/catalog", records);
    });
    connect(save, &QPushButton::clicked, this, [this] {
        if (!saveResearch || !list->currentItem()) return;
        const auto row = list->currentItem()->data(Qt::UserRole).toMap();
        saveResearch({"Artwork", row.value("id").toString(), row.value("title").toString(), row.value("credit").toString()});
    });
}

void GalleryWorkspace::showImage() {
    if (selected.isNull()) { picture->clear(); picture->resize(1, 1); return; }
    const QSize size(qMax(1, selected.width() * zoom->value() / 100),
                     qMax(1, selected.height() * zoom->value() / 100));
    picture->setPixmap(QPixmap::fromImage(selected.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    picture->resize(size);
}

bool GalleryWorkspace::openItem(const QString &id) {
    for (int index = 0; index < list->count(); ++index) {
        auto *row = list->item(index);
        if (row->data(Qt::UserRole).toMap().value("id").toString() != id) continue;
        row->setHidden(false);
        list->setCurrentItem(row);
        return true;
    }
    return false;
}

bool GalleryWorkspace::importFile(const QString &path,const QString &source) {
    if (path.isEmpty()) return false;
    auto records = QSettings().value("gallery/catalog").toMap();
    const auto id = QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex());
    if (openItem(id)) return true;
    if (records.size() >= maxRecords) { detail->setText("The gallery has reached 200 references."); return false; }
    const auto image = readGalleryImage(path);
    if (image.isNull()) { detail->setText("Use a readable PNG or JPEG up to 16 MiB and 12 megapixels."); return false; }
    bool ok = false;
    const auto title = QInputDialog::getText(this, "Artwork title", "Title", QLineEdit::Normal,
                                            QFileInfo(path).completeBaseName(), &ok).trimmed();
    if (!ok || title.isEmpty()) return false;
    const auto credit = QInputDialog::getText(this, "Artwork attribution", "Artist, date, collection, source and license",
                                              QLineEdit::Normal, source, &ok).trimmed();
    if (!ok) return false;
    const QVariantMap record{{"id", id}, {"path", path}, {"title", title.left(160)},
        {"approval","pending"}, {"source",source}, {"credit", credit.isEmpty() ? QString("Attribution and rights unspecified") : credit.left(1000)}};
    records.insert(id, record);
    QSettings().setValue("gallery/catalog", records);
    auto *item=new QListWidgetItem(title.left(160),list);
    item->setData(Qt::UserRole,record);
    list->setCurrentItem(item);
    return true;
}
