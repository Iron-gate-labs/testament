#include "wordsofjesus.h"
#include "applicationtheme.h"
#include "cathedralchrome.h"
#include <QPainter>

#include "scriptureengine.h"

#include <QFile>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <algorithm>

namespace {

const QList<JesusExcerpt> &collection() {
    static const auto excerpts = [] {
        QList<JesusExcerpt> result;
        QFile source(":/testament-scripture/words-of-jesus.json");
        if (!source.open(QIODevice::ReadOnly)) return result;
        const auto data = QJsonDocument::fromJson(source.readAll()).object();
        if (data.value("translation").toString() != JesusExcerpt::translation()) return result;
        for (const auto &entry : data.value("passages").toArray()) {
            const auto object = entry.toObject();
            result.append({object.value("book").toString(), object.value("chapter").toInt(),
                           object.value("first").toInt(), object.value("last").toInt(),
                           object.value("text").toString()});
        }
        return result;
    }();
    return excerpts;
}
}

QString JesusExcerpt::citation() const {
    static const QHash<QString, QString> names{{"MAT", "Matthew"}, {"MRK", "Mark"}, {"LUK", "Luke"}, {"JHN", "John"}};
    auto label = QString("%1 %2:%3").arg(names.value(book, book)).arg(chapter).arg(first);
    if (last != first) label += QString("–%1").arg(last);
    return label;
}

QString JesusExcerpt::wordingFrom(ScriptureEngine &engine) const {
    const auto verses = engine.readChapter(translation(), {book, {}, {}, 0, chapter});
    QStringList selected;
    int expected = first;
    for (const auto &[label, wording] : verses) {
        if (label != QString::number(expected)) continue;
        selected.append(wording.simplified());
        if (expected == last) {
            const auto passage = selected.join(' ');
            const auto start = passage.indexOf(text);
            if (start >= 0) return passage.mid(start, text.size());
            break;
        }
        ++expected;
    }
    return {};
}

WordsOfJesus::WordsOfJesus(ScriptureEngine &engine) : engine(engine) {
    setObjectName("wordsOfJesus");

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 12, 20, 12);
    layout->setSpacing(4);

    const auto makeLabel = [this](const QString &text, const char *name) {
        auto *label = new QLabel(text, this);
        label->setObjectName(name);
        label->setTextFormat(Qt::PlainText);
        label->setAlignment(Qt::AlignCenter);
        return label;
    };
    const auto separator = [this, layout] {
        auto *line = new QFrame(this);
        line->setObjectName("wordsSeparator");
        line->setFixedSize(82, 1);
        layout->addWidget(line, 0, Qt::AlignHCenter);
    };
    auto *heading = new QHBoxLayout;
    heading->setSpacing(8);
    heading->addStretch();
    heading->addWidget(makeLabel(QStringLiteral("✝"), "wordsCross"));
    heading->addWidget(makeLabel(tr("Words of Jesus"), "wordsHeading"));
    heading->addStretch();
    layout->addLayout(heading);
    separator();
    quotation = new QLabel;
    quotation->setObjectName("wordsQuotation");
    quotation->setTextFormat(Qt::PlainText);
    quotation->setAlignment(Qt::AlignCenter);
    layout->addWidget(quotation);
    quotation->setWordWrap(true);
    auto quotationPolicy = quotation->sizePolicy();
    quotationPolicy.setHorizontalPolicy(QSizePolicy::Ignored);
    quotation->setSizePolicy(quotationPolicy);
    separator();

    reference = new QPushButton(this);
    reference->setObjectName("wordsReference");
    reference->setToolTip(tr("Open this Scripture excerpt in Scriptures (%1)").arg(JesusExcerpt::translation()));
    auto *controls = new QHBoxLayout;
    controls->setSpacing(8);
    controls->addStretch();
    controls->addWidget(reference);

    refresh = new QToolButton(this);
    refresh->setObjectName("wordsRefresh");
    refresh->setText(QStringLiteral("↻"));
    refresh->setAccessibleName(tr("Show another passage"));
    refresh->setToolTip(refresh->accessibleName());
    refresh->setFocusPolicy(Qt::StrongFocus);
    controls->addWidget(refresh);
    controls->addStretch();
    layout->addLayout(controls);
    layout->addWidget(makeLabel(tr("World English Bible (WEB)"), "wordsAttribution"));
}

void WordsOfJesus::setQuotationText(const QString &text) {
    quotation->setText(text);
    quotation->ensurePolished();
    fitQuotation();
    emit quotationGeometryChanged();
}

void WordsOfJesus::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    fitQuotation();
}

void WordsOfJesus::paintEvent(QPaintEvent *) {
    const auto theme = applicationMenuTheme(selectedApplicationTheme());
    const bool cathedral = selectedApplicationTheme() == ApplicationTheme::Illuminated;
    auto panel = cathedral ? QColor("#f3ddb4") : theme.background;
    panel.setAlpha(232);
    QPainter painter(this);
    painter.fillRect(rect(), panel);
    if (cathedral) {
        static const QPixmap vellum(":/testament-cathedral/art/parchment.png");
        painter.setOpacity(0.76);
        painter.drawTiledPixmap(rect().adjusted(3,3,-3,-3), vellum);
        painter.setOpacity(1.0);
        static const QPixmap frame(":/testament-artwork/welcome/courtyard-devotional.png");
        if (frame.size() == QSize(160,96) && width() > 24 && height() > 24) {
            const int xs[]{0,12,148,160}, ys[]{0,12,84,96};
            const int dx[]{0,12,width()-12,width()}, dy[]{0,12,height()-12,height()};
            for (int row=0; row<3; ++row) for (int col=0; col<3; ++col) {
                if (row == 1 && col == 1) continue;
                painter.drawPixmap(QRect(dx[col],dy[row],dx[col+1]-dx[col],dy[row+1]-dy[row]),frame,
                                   QRect(xs[col],ys[row],xs[col+1]-xs[col],ys[row+1]-ys[row]));
            }
        } else paintCathedralFrame(painter, rect());
    }
    painter.setPen(theme.branch);
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

void WordsOfJesus::fitQuotation() {
    const auto margins = layout()->contentsMargins();
    const int textWidth = width() - margins.left() - margins.right();
    if (textWidth <= 0) return;
    quotation->setMinimumHeight(0);
    quotation->setMaximumHeight(QWIDGETSIZE_MAX);
    quotation->setFixedHeight(quotation->heightForWidth(textWidth));
}

void WordsOfJesus::restoreSelection() {
    const auto saved = QSettings().value("theme/lastJesusExcerpt").toString();
    const auto &passages = collection();
    const auto found = std::find_if(passages.cbegin(), passages.cend(), [&saved](const auto &passage) {
        return passage.citation() == saved;
    });
    if (found == passages.cend()) selectNext();
    else displayExcerpt(*found);
}

void WordsOfJesus::selectNext() {
    const auto &passages = collection();
    if (passages.isEmpty()) {
        setQuotationText(tr("Passages unavailable."));
        reference->hide();
        refresh->hide();
        return;
    }

    const auto previous = current.citation();
    const auto last = std::find_if(passages.cbegin(), passages.cend(), [&previous](const auto &entry) {
        return entry.citation() == previous;
    });
    int index = 0;
    if (passages.size() > 1) {
        index = QRandomGenerator::global()->bounded(int(passages.size() - (last != passages.cend())));
        if (last != passages.cend() && index >= std::distance(passages.cbegin(), last)) ++index;
    }
    displayExcerpt(passages.at(index));
}

void WordsOfJesus::displayExcerpt(const JesusExcerpt &excerpt) {
    current = excerpt;
    QSettings().setValue("theme/lastJesusExcerpt", current.citation());
    const auto fromCorpus = current.wordingFrom(engine);
    setQuotationText(fromCorpus.isEmpty() ? current.text : fromCorpus);
    quotation->setToolTip(fromCorpus.isEmpty() ? tr("Bundled offline World English Bible excerpt") : QString{});
    reference->setText(current.citation());
    reference->setAccessibleName(tr("Open Scripture excerpt %1 in Scriptures (%2)").arg(current.citation(), JesusExcerpt::translation()));
    emit excerptChanged();
}
