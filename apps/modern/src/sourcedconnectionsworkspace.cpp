#include <QInputDialog>
#include <QMenu>
#include "sourcedconnectionsworkspace.h"

#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QGraphicsRectItem>
#include <QStackedWidget>
#include <QSet>
#include <cmath>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>

namespace {
const auto &osis = ScriptureEngine::canonicalOsisBooks();
}

SourcedConnectionsWorkspace::SourcedConnectionsWorkspace(ScriptureEngine &engine, QString path, QWidget *parent)
    : QWidget(parent), database(std::move(path)), scripture(engine), books(engine.books()) {
    auto *layout = new QGridLayout(this);
    book = new QComboBox;
    book->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    for (const auto &item : books) book->addItem(item.name, item.order);
    book->setAccessibleName("Source book");
    chapter = new QSpinBox;
    chapter->setRange(1, 999);
    chapter->setPrefix("Ch. ");
    chapter->setAccessibleName("Source chapter");
    verse = new QSpinBox;
    verse->setRange(-1, 999);
    verse->setSpecialValueText("All verses");
    verse->setPrefix("v. ");
    verse->setValue(-1);
    verse->setAccessibleName("Source verse");
    direction = new QComboBox;
    direction->addItems({"Outgoing", "Incoming"});
    testament = new QComboBox;
    testament->addItems({"Both Testaments", "Old Testament", "New Testament"});
    targetBook = new QComboBox;
    targetBook->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    targetBook->addItem("All related books", 0);
    for (const auto &item : books) targetBook->addItem(item.name, item.order);
    auto *load = new QPushButton("Find links");
    status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    rows = new QListWidget;
    rows->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(rows,&QListWidget::customContextMenuRequested,this,[this](const QPoint &point) {
        QMenu menu;
        auto *minimum=menu.addAction("Set minimum publisher votes…");
        auto *clear=menu.addAction("Clear vote filter");
        clear->setEnabled(minimumVotes>0);
        const auto choice=menu.exec(rows->viewport()->mapToGlobal(point));
        if (choice==clear) minimumVotes=0;
        else if (choice==minimum) {
            bool ok=false;
            const int value=QInputDialog::getInt(this,"Publisher vote filter","Minimum votes",
                                                minimumVotes,0,1000000,1,&ok);
            if (!ok) return;
            minimumVotes=value;
        } else return;
        refresh();
    });
    rows->setAccessibleName("Sourced cross-references");
    graph = new QGraphicsScene(this);
    graphView = new QGraphicsView(graph);
    graphView->setAccessibleName("Cross-reference relationship graph");
    graphView->setDragMode(QGraphicsView::ScrollHandDrag);
    graphView->setBackgroundBrush(QColor("#ead8ab"));
    auto *views = new QStackedWidget;
    views->addWidget(rows);
    views->addWidget(graphView);
    auto *showGraph = new QPushButton("Graph");
    showGraph->setCheckable(true);
    auto *zoom = new QPushButton("Zoom graph");
    auto *reset = new QPushButton("Fit graph");
    auto *expand = new QPushButton("Expand node");
    auto *collapse = new QPushButton("Collapse branch");
    zoom->setEnabled(false);
    reset->setEnabled(false);
    connect(showGraph, &QPushButton::toggled, this, [=](bool enabled) {
        views->setCurrentIndex(enabled ? 1 : 0);
        zoom->setEnabled(enabled);
        reset->setEnabled(enabled);
        expand->setVisible(enabled); collapse->setVisible(enabled);
        if (enabled && !graph->items().isEmpty()) graphView->fitInView(graph->sceneRect(), Qt::KeepAspectRatio);
    });
    connect(zoom, &QPushButton::clicked, this, [this] {
        if (graphView->transform().m11() < 4) graphView->scale(1.35, 1.35);
    });
    connect(reset, &QPushButton::clicked, this, [this] {
        if (!graph->items().isEmpty()) graphView->fitInView(graph->sceneRect(), Qt::KeepAspectRatio);
    });
    connect(graph, &QGraphicsScene::selectionChanged, this, [this] {
        const auto selected = graph->selectedItems();
        if (!selected.isEmpty()) rows->setCurrentRow(selected.first()->data(0).toInt());
    });
    expand->hide(); collapse->hide();
    connect(expand,&QPushButton::clicked,this,&SourcedConnectionsWorkspace::expandBranch);
    connect(collapse,&QPushButton::clicked,this,&SourcedConnectionsWorkspace::collapseBranch);
    detail = new QPlainTextEdit;
    detail->setReadOnly(true);
    jump = new QPushButton("Open related passage");
    follow = new QPushButton("Explore related reference");
    layout->addWidget(book, 0, 0, 1, 2);
    layout->addWidget(chapter, 0, 2);
    layout->addWidget(verse, 0, 3);
    layout->addWidget(direction, 1, 0);
    layout->addWidget(testament, 1, 1);
    layout->addWidget(targetBook, 1, 2);
    layout->addWidget(load, 1, 3);
    layout->addWidget(status, 2, 0, 1, 4);
    layout->addWidget(views, 3, 0, 1, 2);
    layout->addWidget(detail, 3, 2, 1, 2);
    layout->addWidget(jump, 4, 0, 1, 2);
    layout->addWidget(follow, 4, 2, 1, 2);
    layout->addWidget(showGraph, 5, 0);
    layout->addWidget(zoom, 5, 1, 1, 2);
    layout->addWidget(reset, 5, 3);
    layout->addWidget(expand,7,0,1,2);
    layout->addWidget(collapse,7,2,1,2);
    auto *save = new QPushButton("Save reference to Study");
    save->setEnabled(false);
    layout->addWidget(save, 6, 0, 1, 2);
    auto *preview = new QPushButton("Preview chapters");
    preview->setEnabled(false);
    layout->addWidget(preview, 6, 2, 1, 2);
    connect(preview, &QPushButton::clicked, this, [this] {
        const int row = rows->currentRow();
        if (row < 0 || row >= results.relationships.size()) return;
        const auto relation = results.relationships.at(row);
        QDialog dialog(this);
        dialog.setWindowTitle("Scripture chapter previews");
        auto *panels = new QGridLayout(&dialog);
        int column = 0;
        for (const auto &label : {relation.from, relation.to}) {
            const auto components = label.split('-').value(0).split('.');
            const auto book = books.value(osis.indexOf(components.value(0)));
            auto chapter = book;
            chapter.chapter = components.value(1).toInt();
            auto *panel = new QPlainTextEdit;
            panel->setReadOnly(true);
            QStringList text;
            for (const auto &verse : scripture.readChapter(edition, chapter))
                text.append(verse.first + " " + verse.second);
            panel->setPlainText(label + "\n" + book.name + " " + QString::number(chapter.chapter) +
                " • " + edition + "\nChapter preview. Exact verse mapping is unqualified.\n\n" +
                (text.isEmpty() ? "Chapter unavailable." : text.join("\n\n")));
            panels->addWidget(panel, 0, column++);
        }
        dialog.resize(720, 460);
        dialog.exec();
    });
    connect(save, &QPushButton::clicked, this, [this] {
        const auto row = rows->currentRow();
        if (row < 0 || row >= results.relationships.size() || !saveResearch) return;
        const auto &entry = results.relationships.at(row);
        const auto label = entry.from + " → " + entry.to;
        saveResearch({"Connections", results.version + "/" + entry.from + "/" + entry.to,
                      label, results.source + "\n" + results.license + "\n" + results.url});
    });
    connect(load, &QPushButton::clicked, this, &SourcedConnectionsWorkspace::refresh);
    connect(rows, &QListWidget::currentRowChanged, this, [this, save, preview](int index) {
        const bool valid = index >= 0 && index < results.relationships.size();
        jump->setEnabled(valid);
        save->setEnabled(valid);
        preview->setEnabled(valid && !edition.isEmpty());
        follow->setEnabled(valid);
        if (!valid) { detail->clear(); return; }
        const auto &link = results.relationships.at(index);
        detail->setPlainText("General cross-reference\n\n" + link.from + " → " + link.to +
            "\nPublisher votes • " + QString::number(link.votes) +
            "\n\n" + results.source + "\nSnapshot • " + results.version + "\nLicense • " +
            results.license + " • https://creativecommons.org/licenses/by/4.0/\n" + results.url +
            "\n\nPublisher OSIS labels retained. The passage action opens the related book, chapter, and verse. "
            "Exact verse correspondence to installed editions is unverified.");
    });
    auto selected = [this] { return relatedReference(rows->currentRow()).split('-').value(0).split('.'); };
    connect(jump, &QPushButton::clicked, this, [this, selected] {
        const auto target = selected();
        const int order = osis.indexOf(target.value(0)) + 1;
        for (const auto &item : books)
            if (item.order == order && openChapter)
                openChapter(item.book, target.value(1).toInt(), target.value(2));
    });
    connect(follow, &QPushButton::clicked, this, [this, selected] {
        const auto target = selected();
        const int order = osis.indexOf(target.value(0)) + 1;
        if (order < 1) return;
        book->setCurrentIndex(book->findData(order));
        chapter->setValue(target.value(1).toInt());
        verse->setValue(target.value(2).toInt());
        refresh();
    });
}

void SourcedConnectionsWorkspace::setChapter(const QString &code, int number, const QString &translationId,
                                            const QString &verseLabel) {
    edition = translationId;
    for (const auto &item : books)
        if (item.book == code) book->setCurrentIndex(book->findData(item.order));
    chapter->setValue(qMax(1, number));
    bool numeric = false;
    const int selected = verseLabel.toInt(&numeric);
    verse->setValue(numeric && selected > 0 ? selected : -1);
    refresh();
}

QString SourcedConnectionsWorkspace::relatedReference(int row) const {
    const auto entry = results.relationships.value(row);
    return resultIncoming ? entry.from : entry.to;
}

void SourcedConnectionsWorkspace::refresh() {
    branchRow=-1;
    rootRows=0;
    rows->clear();
    graph->clear();
    jump->setEnabled(false);
    follow->setEnabled(false);
    resultIncoming = direction->currentIndex() == 1;
    results = findSourcedConnections(database, book->currentData().toInt(), chapter->value(), verse->value(),
                                    resultIncoming, testament->currentIndex(), targetBook->currentData().toInt(),minimumVotes);
    if (!results.error.isEmpty()) { status->setText(results.error); return; }
    rootRows=results.relationships.size();
    status->setText(QString("%1 links shown • graph up to 12 nodes plus one expanded branch").arg(rootRows) +
                    (minimumVotes ? QString(" • %1 votes or more").arg(minimumVotes) : QString{}));
    for (int i = 0; i < results.relationships.size(); ++i) rows->addItem(relatedReference(i));
    if (rows->count()) rows->setCurrentRow(0);
    populateGraph();
}

void SourcedConnectionsWorkspace::collapseBranch() {
    if (branchRow<0) return;
    const auto selected=branchRow;
    branchRow=-1;
    while (rows->count()>rootRows) delete rows->takeItem(rows->count()-1);
    results.relationships.resize(rootRows);
    rows->setCurrentRow(selected);
    populateGraph();
}

void SourcedConnectionsWorkspace::expandBranch() {
    const auto row=rows->currentRow();
    if (row<0 || row>=qMin(12,rootRows)) return;
    if (branchRow==row) return;
    collapseBranch();
    const auto reference=relatedReference(row).section('-',0,0).split('.');
    const auto order=osis.indexOf(reference.value(0))+1;
    const auto number=reference.value(1).toInt(), label=reference.value(2).toInt();
    if (order<=0 || number<=0 || label<1) return;
    const auto next=findSourcedConnections(database,order,number,label,resultIncoming,
                                           testament->currentIndex(),targetBook->currentData().toInt(),minimumVotes);
    QSet<QString> seen;
    for(int i=0;i<qMin(12,rootRows);++i) seen.insert(relatedReference(i));
    const auto origin=QString("%1.%2").arg(osis.value(book->currentData().toInt()-1)).arg(chapter->value());
    for(const auto &link:next.relationships) {
        const auto target=resultIncoming ? link.from : link.to;
        if (seen.contains(target) || target.startsWith(origin+".")) continue;
        seen.insert(target);
        results.relationships.append(link);
        rows->addItem(target);
        if (results.relationships.size()-rootRows==6) break;
    }
    if (results.relationships.size()==rootRows) {
        status->setText("No distinct related passages are available for this node.");
        return;
    }
    branchRow=row;
    rows->setCurrentRow(row);
    status->setText(QString("%1 links • %2 added to the selected branch").arg(rootRows).arg(results.relationships.size()-rootRows));
    populateGraph();
}

void SourcedConnectionsWorkspace::populateGraph() {
    graph->clear();
    const int shown=qMin(12,rootRows);
    if (!shown) return;
    const QPen edge(resultIncoming ? QColor("#7b462d") : QColor("#806834"),
                    2,resultIncoming ? Qt::DashLine : Qt::SolidLine);
    QPointF branch;
    const auto addNode=[this,&edge](int row,const QPointF &from,const QPointF &point) {
        auto *line=graph->addLine(QLineF(from,point),edge);
        line->setZValue(-1);
        auto *node=graph->addRect(-65,-16,130,32,QPen(QColor("#805b2d")),QBrush(QColor("#f0dfb8")));
        node->setPos(point);
        node->setFlag(QGraphicsItem::ItemIsSelectable);
        node->setData(0,row);
        const auto ref=relatedReference(row);
        node->setToolTip(ref.toHtmlEscaped());
        auto *label=new QGraphicsSimpleTextItem(ref.size()>18 ? ref.left(15)+"…" : ref,node);
        label->setBrush(QColor("#442b18"));
        label->setPos(-label->boundingRect().width()/2,-label->boundingRect().height()/2);
        label->setAcceptedMouseButtons(Qt::NoButton);
    };
    QSet<QString> drawn;
    for(int row=0;row<shown;++row) {
        const double angle=6.283185307*row/shown;
        const QPointF point(std::cos(angle)*275,std::sin(angle)*185);
        const auto reference=relatedReference(row);
        if (drawn.contains(reference) && row!=branchRow) continue;
        drawn.insert(reference);
        addNode(row,{},point);
        if (row==branchRow) branch=point;
    }
    for (int row=rootRows;row<results.relationships.size();++row) {
        const int count=results.relationships.size()-rootRows;
        const double angle=std::atan2(branch.y(),branch.x()) + (row-rootRows-(count-1)/2.0)*0.55;
        addNode(row,branch,branch+QPointF(std::cos(angle)*205,std::sin(angle)*175));
    }
    auto *center=graph->addRect(-66,-20,132,40,QPen(QColor("#67451f")),QBrush(QColor("#684420")));
    auto *label=new QGraphicsSimpleTextItem(book->currentText()+" "+QString::number(chapter->value())+
                      (verse->value()<0 ? QString{} : ":"+QString::number(verse->value())),center);
    label->setBrush(QColor("#f5e4b8"));
    label->setPos(-label->boundingRect().width()/2,-label->boundingRect().height()/2);
    graph->setSceneRect(graph->itemsBoundingRect().adjusted(-12,-12,12,12));
    if (graphView->isVisible()) graphView->fitInView(graph->sceneRect(),Qt::KeepAspectRatio);
}

bool SourcedConnectionsWorkspace::openRelationship(const QString &id) {
    const auto key = id.split('/');
    if (key.size() != 3) return false;
    const auto origin = key.at(1).split('.');
    if (origin.size() != 3) return false;
    const int order = osis.indexOf(origin.at(0)) + 1;
    if (order < 1) return false;
    book->setCurrentIndex(book->findData(order));
    chapter->setValue(origin.at(1).toInt());
    verse->setValue(origin.at(2).toInt());
    direction->setCurrentIndex(0);
    testament->setCurrentIndex(0);
    minimumVotes=0;
    targetBook->setCurrentIndex(0);
    refresh();
    if (results.version != key.at(0)) return false;
    for (int row = 0; row < results.relationships.size(); ++row) {
        if (results.relationships.at(row).from != key.at(1) || results.relationships.at(row).to != key.at(2)) continue;
        rows->setCurrentRow(row);
        rows->scrollToItem(rows->currentItem());
        return true;
    }
    return false;
}
