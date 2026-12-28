#include "scripturepresentation.h"

#include <QPixmap>
#include <QFontDatabase>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextFrame>
#include <QAbstractTextDocumentLayout>
#include <QScopeGuard>

void ScriptureReader::setComfortableWidth(bool enabled) {
    comfortableWidth = enabled;
    updateReadingMargins();
}

void ScriptureReader::resizeEvent(QResizeEvent *event) {
    QTextBrowser::resizeEvent(event);
    updateReadingMargins();
}

void ScriptureReader::updateReadingMargins() {
    const int width = viewport()->width();
    const int padding = qBound(12,width / 28,28);
    const int side = comfortableWidth ? qMax(padding,(width - 760) / 2) : padding;
    auto *root = document()->rootFrame();
    auto format = root->frameFormat();
    if (format.leftMargin() == side && format.rightMargin() == side &&
        format.topMargin() == 14 && format.bottomMargin() == 18) return;
    format.setLeftMargin(side);
    format.setRightMargin(side);
    format.setTopMargin(14);
    format.setBottomMargin(18);
    root->setFrameFormat(format);
}

void styleScriptureBrowser(QTextBrowser &browser) {
    browser.setObjectName("scripturePaper");
    setScriptureSurface(browser, ScriptureSurface::Parchment);
    browser.setOpenLinks(false);
    browser.setOpenExternalLinks(false);
}

namespace {
struct SurfaceColors {
    const char *background;
    const char *text;
    const char *verse;
    const char *link;
    const char *selection;
    const char *selectedText;
    const char *border;
};

SurfaceColors colorsFor(ScriptureSurface surface) {
    switch (surface) {
    case ScriptureSurface::Ivory:
        return {"#f4f0e5", "#302b24", "#8c3025", "#235478", "#c6a660", "#20170d", "#807156"};
    case ScriptureSurface::Charcoal:
        return {"#1c1f24", "#f1efe8", "#f4c542", "#a0d3ff", "#76551b", "#fff4d1", "#515761"};
    case ScriptureSurface::Candlelight:
        return {"#30271e", "#e9d5ac", "#d9a54b", "#f1c883", "#76551b", "#fff4d1", "#807156"};
    case ScriptureSurface::Parchment:
        break;
    }
    return {"#f1e1b8", "#39291a", "#79251a", "#0000ff", "#c6a660", "#20170d", "#807156"};
}
}

ScriptureSurface modernScriptureSurface(const QSettings &settings) {
    const auto choice = settings.value("reader/surface").toString();
    if (choice == "ivory") return ScriptureSurface::Ivory;
    if (choice == "parchment") return ScriptureSurface::Parchment;
    if (choice == "charcoal") return ScriptureSurface::Charcoal;
    if (choice == "candlelight") return ScriptureSurface::Candlelight;
    if (settings.contains("reader/darkSurface"))
        return settings.value("reader/darkSurface").toBool() ? ScriptureSurface::Charcoal : ScriptureSurface::Parchment;
    return ScriptureSurface::Ivory;
}

namespace {
void formatEditorialMarks(QTextDocument &document, bool enabled) {
    static const QRegularExpression marks(QStringLiteral("[\\x{2e00}\\x{2e02}\\x{2e03}]"));
    auto position = document.find(marks);
    if (position.isNull()) return;
    QString family;
    if (enabled) {
        static const auto registered = QFontDatabase::applicationFontFamilies(
            QFontDatabase::addApplicationFont(":/testament-artwork/fonts/TestamentEditorialMarks.ttf")).value(0);
        if (registered.isEmpty()) return;
        family = registered;
    }
    while (!position.isNull()) {
        auto format = position.charFormat();
        if (enabled) format.setFontFamilies({family});
        else format.clearProperty(QTextFormat::FontFamilies);
        position.setCharFormat(format);
        position = document.find(marks, position.selectionEnd());
    }
}
}

void setEditorialMarksFallback(QTextBrowser &browser, bool enabled) {
    if (browser.property("editorialMarksFallback").toBool() == enabled) return;
    browser.setProperty("editorialMarksFallback", enabled);
    formatEditorialMarks(*browser.document(), enabled);
}

void setScriptureSurface(QTextBrowser &browser, ScriptureSurface surface) {
    const auto previous = browser.property("scriptureSurface");
    const bool changed = !previous.isValid() || previous.toInt() != static_cast<int>(surface);
    browser.setProperty("scriptureSurface", static_cast<int>(surface));
    const auto colors = colorsFor(surface);
    const bool parchment = surface == ScriptureSurface::Parchment;
    const auto font = browser.document()->defaultFont();
    // A style change relayouts the document lazily. Until the layout catches up the scroll range
    // shrinks and clamps the reading position, so remember it and restore it afterwards.
    auto *scroll = browser.verticalScrollBar();
    const int position = scroll->value();
    const auto restorePosition = qScopeGuard([&browser, scroll, position] {
        browser.document()->documentLayout()->documentSize();
        if (scroll->value() != position && position <= scroll->maximum()) scroll->setValue(position);
    });
    browser.setStyleSheet(QStringLiteral(
        "QTextBrowser#scripturePaper { background-color:%1; background-image:%2;"
        " color:%3; border:1px solid %4; selection-background-color:%5; selection-color:%6; }")
        .arg(colors.background, parchment ? QStringLiteral("url(:/cathedral/assets/paper-soft.png)") : QStringLiteral("none"),
             colors.text, colors.border, colors.selection, colors.selectedText));

    auto palette = browser.palette();
    palette.setColor(QPalette::Base, QColor(colors.background));
    palette.setColor(QPalette::Text, QColor(colors.text));
    palette.setColor(QPalette::Highlight, QColor(colors.selection));
    palette.setColor(QPalette::HighlightedText, QColor(colors.selectedText));
    browser.setPalette(palette);
    browser.document()->setDefaultStyleSheet(QStringLiteral("a { color:%1; }").arg(colors.link));
    browser.document()->setDefaultFont(font);
    if (!changed) return;

    // Update existing anchors in place so the chapter and both scroll positions stay put.
    struct Anchor {
        int position;
        int length;
        QColor color;
    };
    QList<Anchor> anchors;
    const auto verseLengths = browser.property("scriptureVerseLengths").value<QList<int>>();
    for (auto block = browser.document()->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            const auto format = fragment.charFormat();
            if (!format.anchorHref().isEmpty())
                anchors.append({fragment.position(), fragment.length(), QColor(colors.link)});
            for (const auto &name : format.anchorNames()) {
                if (!name.startsWith("verse-")) continue;
                // Qt marks only the first character of a named anchor.
                const auto length = verseLengths.value(name.mid(6).toInt(), fragment.length());
                anchors.append({fragment.position(), length, QColor(colors.verse)});
            }
        }
    }
    QTextCursor cursor(browser.document());
    cursor.beginEditBlock();
    for (const auto &[position, length, color] : anchors) {
        cursor.setPosition(position);
        cursor.setPosition(position + length, QTextCursor::KeepAnchor);
        QTextCharFormat format;
        format.setForeground(color);
        cursor.mergeCharFormat(format);
    }
    cursor.endEditBlock();
}

QList<int> renderScripture(QTextBrowser &browser, const ScriptureTypography &type,
                           const QString &edition, const QList<QPair<QString, QString>> &verses,
                           const QHash<QString, QColor> &highlights, bool rightToLeft) {
    const auto surface = static_cast<ScriptureSurface>(browser.property("scriptureSurface").toInt());
    const QString verseColor = QString::fromLatin1(colorsFor(surface).verse);
    browser.setProperty("scriptureRender", browser.property("scriptureRender").toUInt() + 1);
    QString html = "<p align='center'><i>" + edition.toHtmlEscaped() + "</i></p><hr>";
    const QString direction = rightToLeft ? QStringLiteral(" dir='rtl'") : QString{};
    QList<int> verseLengths;
    verseLengths.reserve(verses.size());
    if (!type.versePerLine) html += "<p" + direction + ">";
    for (int row = 0; row < verses.size(); ++row) {
        const auto &verse = verses.at(row);
        verseLengths.append(verse.first.size());
        if (type.versePerLine) html += "<p" + direction + " style='margin-bottom:8px;'>";
        html += "<a name='verse-" + QString::number(row) + "' style='color:" + verseColor + ";font-weight:bold'>" +
                verse.first.toHtmlEscaped() + "</a> &nbsp;<span style='white-space:pre-wrap";
        if (highlights.contains(verse.first)) html += ";color:#39291a;background-color:" + highlights.value(verse.first).name();
        html += "'>" + verse.second.toHtmlEscaped() + "</span>";
        html += type.versePerLine ? "</p>" : " ";
    }
    if (!type.versePerLine) html += "</p>";
    browser.setProperty("scriptureVerseLengths", QVariant::fromValue(verseLengths));
    browser.document()->setDefaultFont(type.font);
    browser.setHtml(html);
    if (auto *reader = dynamic_cast<ScriptureReader *>(&browser)) reader->updateReadingMargins();
    else browser.document()->setDocumentMargin(12);
    if (browser.property("editorialMarksFallback").toBool() &&
        (html.contains(QChar(0x2e00)) || html.contains(QChar(0x2e02)) || html.contains(QChar(0x2e03))))
        formatEditorialMarks(*browser.document(), true);
    QTextCursor formatting(browser.document());
    formatting.select(QTextCursor::Document);
    QTextBlockFormat blockFormat;
    blockFormat.setLineHeight(type.spacing, QTextBlockFormat::ProportionalHeight);
    formatting.mergeBlockFormat(blockFormat);

    QList<int> positions(verses.size(), -1);
    for (auto block = browser.document()->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            for (const auto &name : fragment.charFormat().anchorNames()) {
                if (!name.startsWith("verse-")) continue;
                const int row = name.mid(6).toInt();
                if (row < positions.size()) positions[row] = fragment.position();
            }
        }
    }
    browser.moveCursor(QTextCursor::Start);
    browser.verticalScrollBar()->setValue(0);
    browser.setExtraSelections({});
    return positions;
}
