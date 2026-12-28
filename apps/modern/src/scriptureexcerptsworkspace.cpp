#include <QMenu>
#include "scriptureexcerptsworkspace.h"

#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QGraphicsItem>
#include <QStackedWidget>
#include <QSpinBox>
#include <QTreeWidgetItemIterator>
#include <memory>

ExcerptsWorkspace::ExcerptsWorkspace(ScriptureEngine &engine, const QString &path, bool genealogy, QWidget *parent)
    : QWidget(parent) {
    auto *layout = new QGridLayout(this);
    auto data = std::make_shared<ScriptureExcerpts>(loadScriptureExcerpts(path, engine));
    auto *source = new QLabel(data->error.isEmpty()
        ? (genealogy ? "Textual lineage as listed in each selected account • World English Bible"
                     : "Relative narrative order • World English Bible • Calendar dates unassigned")
        : data->error);
    source->setTextFormat(Qt::PlainText);
    source->setWordWrap(true);
    layout->addWidget(source, 0, 0, 1, 2);
    if (!data->error.isEmpty()) return;

    auto *account = new QComboBox;
    auto *search = new QLineEdit;
    search->setPlaceholderText(genealogy ? "Find a person in this account" : "Find an event");
    auto *tree = new QTreeWidget;
    tree->setHeaderHidden(true);
    tree->setAccessibleName(genealogy ? "Textual family tree" : "Narrative timeline");
    auto *evidence = new QPlainTextEdit;
    evidence->setReadOnly(true);
    auto *open = new QPushButton("Open source Scripture");
    layout->addWidget(account, 1, 0);
    layout->addWidget(search, 1, 1);
    auto *view=new QStackedWidget;
    view->addWidget(tree);
    layout->addWidget(view,2,0);
    auto *controls=new QHBoxLayout;
    layout->addLayout(controls,4,0,1,2);
    auto *zoom=new QSpinBox;
    zoom->setRange(80,160);
    zoom->setValue(100);
    zoom->setSuffix("%");
    controls->addWidget(zoom);
    const auto treeFont=tree->font();
    connect(zoom,&QSpinBox::valueChanged,tree,[tree,treeFont](int percent) {
        auto font=treeFont;
        font.setPointSizeF(qMax(6.0,treeFont.pointSizeF()*percent/100.0));
        tree->setFont(font);
    });
    QGraphicsScene *timeline=nullptr;
    if (genealogy) {
        auto *ancestors=new QPushButton("Show ancestor path");
        auto *expand=new QPushButton("Expand descendants");
        auto *collapse=new QPushButton("Collapse tree");
        for (auto *button : {ancestors,expand,collapse}) controls->addWidget(button);
        connect(ancestors,&QPushButton::clicked,tree,[tree] {
            auto *selected=tree->currentItem();
            if (!selected) return;
            tree->collapseAll();
            for (auto *node=selected->parent();node;node=node->parent()) node->setExpanded(true);
            tree->scrollToItem(selected);
        });
        connect(expand,&QPushButton::clicked,tree,[tree] {
            if (auto *selected=tree->currentItem()) {
                for (QTreeWidgetItemIterator item(selected); *item; ++item) {
                    auto *ancestor=*item;
                    while (ancestor && ancestor!=selected) ancestor=ancestor->parent();
                    if (!ancestor) break;
                    (*item)->setExpanded(true);
                }
            }
        });
        connect(collapse,&QPushButton::clicked,tree,&QTreeWidget::collapseAll);
    } else {
        timeline=new QGraphicsScene(this);
        auto *graphic=new QGraphicsView(timeline);
        graphic->setAccessibleName("Relative chronology graph");
        graphic->setDragMode(QGraphicsView::ScrollHandDrag);
        graphic->setBackgroundBrush(QColor("#ead8ab"));
        view->addWidget(graphic);
        auto *plot=new QPushButton("Timeline");
        plot->setCheckable(true);
        controls->addWidget(plot);
        connect(plot,&QPushButton::toggled,view,[view](bool graph){view->setCurrentIndex(graph?1:0);});
        connect(zoom,&QSpinBox::valueChanged,graphic,[graphic](int percent) {
            graphic->resetTransform(); graphic->scale(percent/100.0,percent/100.0);
        });
        connect(timeline,&QGraphicsScene::selectionChanged,tree,[timeline,tree]{
            const auto items=timeline->selectedItems();
            if (!items.isEmpty()) tree->setCurrentItem(tree->topLevelItem(items.first()->data(0).toInt()));
        });
    }
    layout->addWidget(evidence, 2, 1);
    layout->addWidget(open, 3, 1);
    auto *save = new QPushButton("Save to Study");
    save->setEnabled(false);
    layout->addWidget(save, 3, 0);
    layout->setColumnStretch(1, 1);
    if (genealogy) {
        for (const auto &item : data->lineages) account->addItem(item.title);
    } else {
        account->addItem("All eras");
        QStringList eras;
        for (const auto &event : data->events)
            if (!eras.contains(event.era)) eras.append(event.era);
        account->addItems(eras);
    }
    auto selected = std::make_shared<ScriptureReference>();
    auto rebuild = [=] {
        tree->clear();
        if (timeline) timeline->clear();
        evidence->clear();
        open->setEnabled(false);
        save->setEnabled(false);
        if (genealogy) {
            const auto &item = data->lineages.at(account->currentIndex());
            QHash<QString, QTreeWidgetItem *> people;
            for (int i = 0; i < item.edges.size(); ++i) {
                const auto &edge = item.edges.at(i);
                auto *parentItem = people.value(edge.parentId);
                if (!parentItem) {
                    parentItem = new QTreeWidgetItem(tree, {edge.parent});
                    parentItem->setData(0, Qt::UserRole, i);
                    people.insert(edge.parentId, parentItem);
                }
                auto *child = new QTreeWidgetItem(parentItem, {edge.child});
                child->setData(0, Qt::UserRole, i);
                people.insert(edge.childId, child);
            }
            tree->expandAll();
        } else {
            for (int i = 0; i < data->events.size(); ++i) {
                const auto &event = data->events.at(i);
                if (account->currentIndex() && event.era != account->currentText()) continue;
                if (!event.title.contains(search->text(), Qt::CaseInsensitive)) continue;
                auto *row = new QTreeWidgetItem(tree, {event.title});
                row->setData(0, Qt::UserRole, i);
                const auto ordinal=tree->topLevelItemCount()-1;
                const int y=ordinal*45;
                if (ordinal>0) timeline->addLine(10,y-45,10,y,QPen(QColor("#836539"),2));
                timeline->addEllipse(5,y-5,10,10,QPen(QColor("#795a2a")),QBrush(QColor("#795a2a")));
                auto *node=timeline->addSimpleText(event.title);
                node->setBrush(QColor("#462f18"));
                node->setPos(26,y-10);
                node->setFlag(QGraphicsItem::ItemIsSelectable);
                node->setData(0,ordinal);
            }
        }
        if (genealogy && !search->text().trimmed().isEmpty()) {
            auto matches = tree->findItems(search->text().trimmed(), Qt::MatchContains | Qt::MatchRecursive);
            if (!matches.isEmpty()) tree->setCurrentItem(matches.first());
        } else if (tree->topLevelItemCount()) tree->setCurrentItem(tree->topLevelItem(0));
    };
    connect(tree, &QTreeWidget::currentItemChanged, this, [=](QTreeWidgetItem *item) {
        save->setEnabled(item != nullptr);
        if (!item) { open->setEnabled(false); return; }
        const int index = item->data(0, Qt::UserRole).toInt();
        if (genealogy) {
            const auto &edge = data->lineages.at(account->currentIndex()).edges.at(index);
            *selected = edge.reference;
            evidence->setPlainText(edge.parent + " → " + edge.child + "\nTextual lineage relationship in this account.\n\n" +
                                   edge.evidence);
        } else {
            const auto &event = data->events.at(index);
            *selected = event.reference;
            evidence->setPlainText(event.title + "\n" + event.era + "\nRelative narrative sequence • calendar date unspecified\n\n" + event.evidence);
        }
        open->setEnabled(true);
    });
    evidence->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(evidence,&QPlainTextEdit::customContextMenuRequested,this,[=,this](const QPoint &point) {
        std::unique_ptr<QMenu> menu(evidence->createStandardContextMenu());
        menu->addSeparator();
        auto *places=menu->addAction("Find places in the source chapter");
        places->setEnabled(tree->currentItem() && selected->chapter>0);
        if (menu->exec(evidence->viewport()->mapToGlobal(point))==places && openPlaces)
            openPlaces(*selected);
    });
    connect(account, &QComboBox::currentIndexChanged, this, rebuild);
    connect(search, &QLineEdit::textChanged, this, rebuild);
    connect(open, &QPushButton::clicked, this, [=] {
        if (openScripture) openScripture(data->edition, *selected);
    });
    connect(save, &QPushButton::clicked, this, [=] {
        const auto *item = tree->currentItem();
        if (!item || !saveResearch) return;
        const int index = item->data(0, Qt::UserRole).toInt();
        const auto &ref = *selected;
        const auto source = QString("World English Bible • %1 %2:%3%4")
            .arg(ref.book).arg(ref.chapter).arg(ref.firstVerse)
            .arg(ref.lastVerse.isEmpty() ? QString{} : "–" + ref.lastVerse);
        if (genealogy) {
            const auto &lineage = data->lineages.at(account->currentIndex());
            const auto &edge = lineage.edges.at(index);
            const auto id = item->parent() ? edge.childId : edge.parentId;
            saveResearch({"Genealogies", lineage.id + '/' + id, item->text(0), lineage.title + "\n" + source});
        } else {
            const auto &event = data->events.at(index);
            saveResearch({"Chronicles", event.id, event.title, source});
        }
    });
    firstRecord = [=](const QString &edition, const QString &book, int chapter) -> QString {
        if (edition != data->edition) return {};
        if (genealogy) {
            for (const auto &account : data->lineages)
                for (const auto &edge : account.edges)
                    if (edge.reference.book == book && edge.reference.chapter == chapter)
                        return account.id + '/' + edge.parentId;
        } else {
            for (const auto &event : data->events)
                if (event.reference.book == book && event.reference.chapter == chapter) return event.id;
        }
        return {};
    };
    openRecord = [=](const QString &id) {
        search->clear();
        if (genealogy) {
            const auto key = id.split('/');
            if (key.size() != 2) return false;
            int idx = 0;
            while (idx < data->lineages.size() && data->lineages.at(idx).id != key[0]) ++idx;
            if (idx == data->lineages.size()) return false;
            account->setCurrentIndex(idx);
            rebuild();
            for (QTreeWidgetItemIterator item(tree); *item; ++item) {
                const auto &edge = data->lineages.at(idx).edges.at((*item)->data(0, Qt::UserRole).toInt());
                if (((*item)->parent() ? edge.childId : edge.parentId) != key[1]) continue;
                tree->setCurrentItem(*item);
                tree->scrollToItem(*item);
                return true;
            }
        } else {
            account->setCurrentIndex(0);
            rebuild();
            for (int row = 0; row < tree->topLevelItemCount(); ++row) {
                auto *item = tree->topLevelItem(row);
                if (data->events.at(item->data(0, Qt::UserRole).toInt()).id != id) continue;
                tree->setCurrentItem(item);
                tree->scrollToItem(item);
                return true;
            }
        }
        return false;
    };
    rebuild();
}
