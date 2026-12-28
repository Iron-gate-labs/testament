#include "savedpanels.h"
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QUuid>
#include <QVBoxLayout>

QWidget *createSavedPanels(const QString &group, const QString &noun, QWidget *parent,
                          const std::function<QWidget *(const QString &, QWidget *)> &factory) {
    auto *page = new QWidget(parent);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *bar = new QHBoxLayout;
    auto *add = new QPushButton("Add " + noun);
    auto *remove = new QPushButton("Remove " + noun);
    bar->addWidget(add);
    bar->addWidget(remove);
    bar->addStretch();
    layout->addLayout(bar);
    auto *tabs = new QTabWidget;
    tabs->setMovable(false);
    layout->addWidget(tabs, 1);
    const auto savedKey = group + "/panelIds";
    const auto addPanel = [=](const QString &id) {
        auto *child = factory(id == "original" ? group : group + "/panels/" + id, tabs);
        child->setProperty("panelId", id);
        tabs->addTab(child, QSettings().value(group + "/panelLabels/" + id, noun + " " + QString::number(tabs->count() + 1)).toString());
    };
    const auto save = [=] {
        QStringList ids;
        for (int i = 0; i < tabs->count(); ++i) ids << tabs->widget(i)->property("panelId").toString();
        QSettings().setValue(savedKey, ids);
        add->setEnabled(ids.size() < 8);
        remove->setEnabled(ids.size() > 1);
    };
    const auto ids = QSettings().value(savedKey, QStringList{"original"}).toStringList();
    QSet<QString> seen;
    for (const auto &id : ids.mid(0, 8)) {
        if (seen.contains(id) || !QRegularExpression("^[a-z0-9-]{1,40}$").match(id).hasMatch()) continue;
        seen.insert(id);
        addPanel(id);
    }
    if (tabs->count() == 0) addPanel("original");
    save();
    QObject::connect(add, &QPushButton::clicked, page, [=] {
        if (tabs->count() >= 8) return;
        const auto label = QInputDialog::getText(page, "Add " + noun, "Label").trimmed().left(48);
        if (label.isEmpty()) return;
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QSettings().setValue(group + "/panelLabels/" + id, label);
        addPanel(id);
        tabs->setCurrentIndex(tabs->count() - 1);
        save();
    });
    QObject::connect(remove, &QPushButton::clicked, page, [=] {
        if (tabs->count() <= 1 || !tabs->currentWidget()) return;
        if (QMessageBox::question(page, "Remove " + noun,
                "Stop this panel and remove its saved settings? Staged payload files remain untouched.") != QMessageBox::Yes) return;
        auto *child = tabs->currentWidget();
        const auto id = child->property("panelId").toString();
        tabs->removeTab(tabs->currentIndex());
        delete child;
        QSettings settings;
        settings.remove(group + "/panelLabels/" + id);
        if (id == "original") {
            const QStringList keys = group == "torrent" ? QStringList{"metadataBytes", "selection", "peerPort", "magnet", "paused"} :
                QStringList{"jid", "host", "port", "history"};
            for (const auto &key : keys) settings.remove(group + '/' + key);
        } else settings.remove(group + "/panels/" + id);
        save();
    });
    return page;
}
