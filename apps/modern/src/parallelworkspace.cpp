#include "parallelworkspace.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QCheckBox>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QTextBrowser>
#include <memory>

ParallelWorkspace::ParallelWorkspace(ScriptureEngine &scripture, QTextBrowser *primary, QWidget *parent)
    : QWidget(parent), engine(scripture), primaryReader(primary) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *columns = new QHBoxLayout;
    layout->addLayout(columns, 1);
    columns->addWidget(primary, 1);
    comparison = new ScriptureReader;
    rightColumn = comparison;
    comparison->setAccessibleName("Right Scripture column");
    styleScriptureBrowser(*comparison);
    comparison->setContextMenuPolicy(Qt::CustomContextMenu);
    columns->addWidget(comparison, 1);
    comparison->hide();

    linked = new QCheckBox("Link scroll (proportional)");
    linked->setChecked(QSettings().value("reader/linkScroll", false).toBool());
    linked->setToolTip("Matches chapter progress by scroll fraction. Verse positions are unaligned.");
    limitation = new QLabel;
    limitation->setWordWrap(true);
    limitation->setTextFormat(Qt::PlainText);
    auto *footer = new QHBoxLayout;
    footer->addWidget(limitation, 1);
    footer->addWidget(linked);
    layout->addLayout(footer);
    limitation->hide();
    linked->hide();
    auto *leftScroll = primary->verticalScrollBar();
    auto *rightScroll = comparison->verticalScrollBar();
    connect(linked, &QCheckBox::toggled, this, [this, leftScroll, rightScroll](bool checked) {
        QSettings().setValue("reader/linkScroll", checked);
        if (checked) syncScroll(leftScroll, rightScroll);
    });
    connect(leftScroll, &QScrollBar::valueChanged, this, [this, leftScroll, rightScroll] {
        syncScroll(leftScroll, rightScroll);
    });
    connect(rightScroll, &QScrollBar::valueChanged, this, [this, leftScroll, rightScroll] {
        syncScroll(rightScroll, leftScroll);
    });

    translation = new QComboBox(this);
    translation->setAccessibleName("Right translation");
    translation->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    translation->hide();
    connect(translation, &QComboBox::currentIndexChanged, this, [this] {
        QSettings().setValue("parallel/right", translation->currentData());
        render();
    });
    connect(comparison, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        std::unique_ptr<QMenu> menu(comparison->createStandardContextMenu(position));
        const int cursor = comparison->cursorForPosition(position).position();
        int row = -1;
        for (int i = 0; i < verseStarts.size(); ++i)
            if (verseStarts.at(i) >= 0 && verseStarts.at(i) <= cursor) row = i;
        if (row >= 0 && verseActions)
            verseActions(*menu, translation->currentData().toString(), chapter, verses.at(row));
        menu->exec(comparison->viewport()->mapToGlobal(position));
    });
}

void ParallelWorkspace::setParallel(bool enabled) {
    if (enabled == !rightColumn->isHidden()) return;
    rightColumn->setVisible(enabled);
    translation->setVisible(enabled);
    limitation->setVisible(enabled);
    linked->setVisible(enabled);
    if (enabled) render();
}

void ParallelWorkspace::showChapter(const ScriptureChapter &target, const QString &primaryTranslation,
                                    const ScriptureTypography &type) {
    typography = type;
    chapter = target;
    if (primaryId != primaryTranslation) {
        const auto oldPrimary = primaryId;
        primaryId = primaryTranslation;
        const QSignalBlocker blocker(translation);
        const auto preferred = QSettings().value("parallel/right");
        translation->clear();
        translation->addItem("Choose another translation", "");
        for (const auto &info : engine.translations())
            if (info.first != primaryId) translation->addItem(info.second, info.first);
        int index = translation->findData(preferred);
        if (index < 0 && !oldPrimary.isEmpty()) index = translation->findData(oldPrimary);
        if (index < 0) index = translation->count() > 1 ? 1 : 0;
        translation->setCurrentIndex(index);
    }
    if (!rightColumn->isHidden()) render();
    updating = false;
}

void ParallelWorkspace::render() {
    QScopedValueRollback<bool> rendering(updating, true);
    const auto id = translation->currentData().toString();
    limitation->setText(translation->count() <= 1
        ? "Install a qualified second translation to compare Scripture."
        : "Independent columns. Verse alignment is unverified.");
    verses.clear();
    verseStarts.clear();
    comparison->setExtraSelections({});
    comparison->clear();
    if (id.isEmpty() || chapter.chapter <= 0) return;

    verses = engine.readChapter(id, chapter);
    if (verses.isEmpty()) {
        comparison->setPlainText("Chapter unavailable in this translation.");
        return;
    }
    const auto colors = chapterHighlights ? chapterHighlights(id, chapter) : QHash<QString, QColor>{};
    verseStarts = renderScripture(*comparison, typography, translation->currentText(), verses, colors, id == "oshb");
}

void ParallelWorkspace::syncScroll(QScrollBar *from, QScrollBar *to) {
    if (updating || syncing || !linked->isChecked() || !comparison->isVisible() ||
        from->maximum() == 0 || verses.isEmpty()) return;
    QScopedValueRollback<bool> guard(syncing, true);
    to->setValue(qRound(double(from->value()) / from->maximum() * to->maximum()));
}

int ParallelWorkspace::comparisonPosition() const {
    return comparison->verticalScrollBar()->value();
}

void ParallelWorkspace::restorePosition(int primaryPosition, int secondaryPosition, const QString &edition) {
    const QScopedValueRollback<bool> guard(updating, true);
    const int selected = translation->findData(edition);
    if (selected >= 0) translation->setCurrentIndex(selected);
    primaryReader->verticalScrollBar()->setValue(primaryPosition);
    comparison->verticalScrollBar()->setValue(qMax(0, secondaryPosition));
}
