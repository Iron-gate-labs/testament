#include "localdocument.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QTextDocument>
#include <QUrl>
#include <archive.h>
#include <archive_entry.h>
#include <memory>

#ifdef TESTAMENT_PDF
#include <QPdfDocument>
#endif

namespace {
constexpr qint64 maxSourceBytes = 64 * 1024 * 1024;
constexpr qint64 maxTextBytes = 16 * 1024 * 1024;
constexpr qint64 maxArchiveBytes = 32 * 1024 * 1024;
constexpr qint64 maxEntryBytes = 8 * 1024 * 1024;
constexpr int maxEntries = 2048;

QString fail(LocalDocument &document, const QString &error) {
    document.error = error;
    document.text.clear();
    return error;
}

QByteArray readFile(const QString &path, qint64 maximum, QString &error) {
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink()) {
        error = "Choose a regular local file.";
        return {};
    }
    if (info.size() <= 0 || info.size() > maximum) {
        error = "The selected file is empty or larger than the Library import limit.";
        return {};
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = "The selected file could not be opened.";
        return {};
    }
    const auto bytes = file.read(maximum + 1);
    if (bytes.size() > maximum) {
        error = "The selected file is larger than the Library import limit.";
        return {};
    }
    return bytes;
}

QString decodeUtf8(const QByteArray &bytes, QString &error) {
    QByteArray payload = bytes;
    if (payload.startsWith("\xEF\xBB\xBF")) payload.remove(0, 3);
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text = decoder(payload);
    if (decoder.hasError()) {
        error = "The file is not valid UTF-8 text.";
        return {};
    }
    return text;
}

QString stripActiveMarkup(QString html) {
    html.remove(QRegularExpression(R"(<script\b[^>]*>.*?</script>)",
                                   QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption));
    html.remove(QRegularExpression(R"(<style\b[^>]*>.*?</style>)",
                                   QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption));
    html.remove(QRegularExpression(R"(<(iframe|object|embed|link|meta)\b[^>]*>)",
                                   QRegularExpression::CaseInsensitiveOption));
    return html;
}

QString htmlToPlain(const QString &html) {
    QTextDocument document;
    document.setHtml(stripActiveMarkup(html));
    return document.toPlainText();
}

bool safeArchivePath(QString path) {
    path.replace('\\', '/');
    if (path.isEmpty() || path.startsWith('/') || path.contains("://")) return false;
    const auto parts = path.split('/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;
    for (const auto &part : parts)
        if (part == "." || part == "..") return false;
    return true;
}

QString resolveRelative(const QString &baseDirectory, QString href) {
    href = QUrl::fromPercentEncoding(href.toUtf8());
    href.replace('\\', '/');
    if (href.contains("://") || href.startsWith('/')) return {};
    const auto combined = QDir::cleanPath(QDir(baseDirectory).filePath(href));
    if (combined.startsWith("..") || combined.contains("/../") || !safeArchivePath(combined)) return {};
    return combined;
}

QHash<QString, QByteArray> readZip(const QByteArray &archiveBytes, QString &error) {
    QHash<QString, QByteArray> files;
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    archive_read_support_format_zip(reader.get());
    if (archive_read_open_memory(reader.get(), archiveBytes.constData(), archiveBytes.size()) != ARCHIVE_OK) {
        error = "The EPUB archive could not be opened.";
        return {};
    }
    archive_entry *entry = nullptr;
    qint64 total = 0;
    int count = 0;
    while (archive_read_next_header(reader.get(), &entry) == ARCHIVE_OK) {
        if (++count > maxEntries) {
            error = "The EPUB archive contains too many files.";
            return {};
        }
        const auto name = QString::fromUtf8(archive_entry_pathname(entry));
        if (archive_entry_filetype(entry) == AE_IFDIR) continue;
        if (archive_entry_filetype(entry) != AE_IFREG || !safeArchivePath(name)) {
            error = "The EPUB archive contains an unsafe path.";
            return {};
        }
        const auto declared = archive_entry_size(entry);
        if (declared > maxEntryBytes) {
            error = "An EPUB file exceeds the Library import limit.";
            return {};
        }
        QByteArray bytes;
        char buffer[65536];
        la_ssize_t chunk = 0;
        while ((chunk = archive_read_data(reader.get(), buffer, sizeof buffer)) > 0) {
            if (bytes.size() + chunk > maxEntryBytes || total + bytes.size() + chunk > maxArchiveBytes) {
                error = "The EPUB archive expands beyond the Library import limit.";
                return {};
            }
            bytes.append(buffer, int(chunk));
        }
        if (chunk < 0) {
            error = "The EPUB archive is damaged.";
            return {};
        }
        total += bytes.size();
        files.insert(name, bytes);
    }
    return files;
}

QString attribute(const QString &tag, const QString &name) {
    const QRegularExpression pattern(QString(R"(%1\s*=\s*["']([^"']+)["'])").arg(QRegularExpression::escape(name)),
                                     QRegularExpression::CaseInsensitiveOption);
    const auto match = pattern.match(tag);
    return match.hasMatch() ? match.captured(1) : QString{};
}

QString epubToPlain(const QByteArray &archiveBytes, QString &error) {
    const auto files = readZip(archiveBytes, error);
    if (!error.isEmpty()) return {};
    const auto container = files.value("META-INF/container.xml");
    if (container.isEmpty()) {
        error = "The EPUB is missing META-INF/container.xml.";
        return {};
    }
    const auto containerText = QString::fromUtf8(container);
    const QRegularExpression rootfile(R"(<rootfile\b[^>]*>)", QRegularExpression::CaseInsensitiveOption);
    const auto rootMatch = rootfile.match(containerText);
    const auto opfPath = rootMatch.hasMatch() ? attribute(rootMatch.captured(), "full-path") : QString{};
    if (opfPath.isEmpty() || !safeArchivePath(opfPath) || !files.contains(opfPath)) {
        error = "The EPUB package document is missing or unsafe.";
        return {};
    }
    const auto opf = QString::fromUtf8(files.value(opfPath));
    const auto opfDirectory = QFileInfo(opfPath).path() == "." ? QString{} : QFileInfo(opfPath).path();
    QHash<QString, QString> manifest;
    const QRegularExpression itemTag(R"(<item\b[^>]*>)", QRegularExpression::CaseInsensitiveOption);
    auto items = itemTag.globalMatch(opf);
    while (items.hasNext()) {
        const auto tag = items.next().captured();
        const auto id = attribute(tag, "id");
        const auto href = attribute(tag, "href");
        if (!id.isEmpty() && !href.isEmpty()) manifest.insert(id, href);
    }
    QStringList spine;
    const QRegularExpression itemref(R"(<itemref\b[^>]*>)", QRegularExpression::CaseInsensitiveOption);
    auto refs = itemref.globalMatch(opf);
    while (refs.hasNext()) {
        const auto id = attribute(refs.next().captured(), "idref");
        if (!id.isEmpty()) spine.append(id);
    }
    if (spine.isEmpty()) {
        error = "The EPUB spine is empty.";
        return {};
    }
    QString text;
    for (const auto &id : spine) {
        const auto href = manifest.value(id);
        const auto path = resolveRelative(opfDirectory, href);
        if (path.isEmpty() || !files.contains(path)) continue;
        const auto chapter = htmlToPlain(QString::fromUtf8(files.value(path))).trimmed();
        if (chapter.isEmpty()) continue;
        if (!text.isEmpty()) text += "\n\n";
        text += chapter;
        if (text.size() > maxTextBytes) {
            error = "The EPUB reading copy exceeds the Library size limit.";
            return {};
        }
    }
    if (text.trimmed().isEmpty()) error = "The EPUB did not contain readable chapter text.";
    return text;
}

#ifdef TESTAMENT_PDF
QString pdfToPlain(const QString &path, QString &error) {
    QPdfDocument document;
    const auto status = document.load(path);
    if (status != QPdfDocument::Error::None) {
        error = status == QPdfDocument::Error::IncorrectPassword
            ? "Password-protected PDF files are not opened."
            : "The PDF could not be opened.";
        return {};
    }
    QString text;
    for (int page = 0; page < document.pageCount(); ++page) {
        const auto extracted = document.getAllText(page).text().trimmed();
        if (extracted.isEmpty()) continue;
        if (!text.isEmpty()) text += "\n\n";
        text += extracted;
        if (text.size() > maxTextBytes) {
            error = "The PDF reading copy exceeds the Library size limit.";
            return {};
        }
    }
    if (text.trimmed().isEmpty()) error = "The PDF did not contain extractable text.";
    return text;
}
#endif
}

LocalDocument readLocalDocument(const QString &path) {
    LocalDocument document;
    document.title = QFileInfo(path).completeBaseName();
    const auto suffix = QFileInfo(path).suffix().toLower();
    QString error;
    if (suffix == "txt" || suffix == "md" || suffix == "markdown") {
        const auto bytes = readFile(path, maxTextBytes, error);
        if (!error.isEmpty()) { fail(document, error); return document; }
        auto text = decodeUtf8(bytes, error);
        if (!error.isEmpty()) { fail(document, error); return document; }
        if (suffix != "txt") {
            QTextDocument markdown;
            markdown.setMarkdown(text);
            text = markdown.toPlainText();
            document.format = "Markdown";
        } else {
            document.format = "Plain text";
        }
        document.text = text;
    } else if (suffix == "html" || suffix == "htm" || suffix == "xhtml") {
        const auto bytes = readFile(path, maxTextBytes, error);
        if (!error.isEmpty()) { fail(document, error); return document; }
        const auto html = decodeUtf8(bytes, error);
        if (!error.isEmpty()) { fail(document, error); return document; }
        document.format = "HTML";
        document.text = htmlToPlain(html);
    } else if (suffix == "epub") {
        const auto bytes = readFile(path, maxSourceBytes, error);
        if (!error.isEmpty()) { fail(document, error); return document; }
        document.format = "EPUB";
        document.text = epubToPlain(bytes, error);
        if (!error.isEmpty()) { fail(document, error); return document; }
    } else if (suffix == "pdf") {
#ifdef TESTAMENT_PDF
        document.format = "PDF";
        document.text = pdfToPlain(path, error);
        if (!error.isEmpty()) { fail(document, error); return document; }
#else
        fail(document, "PDF reading is unavailable in this build.");
        return document;
#endif
    } else {
        fail(document, "Supported personal documents are TXT, Markdown, HTML, EPUB and PDF.");
        return document;
    }
    if (document.text.trimmed().isEmpty()) fail(document, "The document did not contain readable text.");
    if (document.text.size() > maxTextBytes) fail(document, "The reading copy exceeds the Library size limit.");
    return document;
}

namespace {
QString safeFormattedHtml(QString html) {
    html = stripActiveMarkup(html);
    html.remove(QRegularExpression(R"(\son[a-z]+\s*=\s*("[^"]*"|'[^']*'|[^\s>]+))",
                                   QRegularExpression::CaseInsensitiveOption));
    html.replace(QRegularExpression(R"((href|src)\s*=\s*["']\s*(https?:|javascript:|//)[^"']*["'])",
                                    QRegularExpression::CaseInsensitiveOption),
                 QStringLiteral("\\1=\"\""));
    return html;
}

QString imageMime(const QString &path) {
    const auto suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "png") return QStringLiteral("image/png");
    if (suffix == "jpg" || suffix == "jpeg") return QStringLiteral("image/jpeg");
    if (suffix == "gif") return QStringLiteral("image/gif");
    if (suffix == "webp") return QStringLiteral("image/webp");
    return {};
}

QString embedLocalImages(QString html, const QHash<QString, QByteArray> &files, const QString &base) {
    const QRegularExpression image(R"(<img\b[^>]*\bsrc\s*=\s*["']([^"']+)["'][^>]*>)",
                                   QRegularExpression::CaseInsensitiveOption);
    auto matches = image.globalMatch(html);
    QString rewritten;
    qsizetype end = 0;
    while (matches.hasNext()) {
        const auto match = matches.next();
        rewritten += html.mid(end, match.capturedStart() - end);
        const auto resolved = resolveRelative(base, match.captured(1));
        const auto mime = imageMime(resolved);
        const auto bytes = files.value(resolved);
        if (!resolved.isEmpty() && !mime.isEmpty() && !bytes.isEmpty() && bytes.size() <= 1500 * 1024)
            rewritten += QStringLiteral("<img src=\"data:%1;base64,%2\">").arg(mime, QString::fromLatin1(bytes.toBase64()));
        end = match.capturedEnd();
    }
    rewritten += html.mid(end);
    return rewritten;
}
}

FormattedDocument readFormattedDocument(const QString &path) {
    FormattedDocument document;
    document.title = QFileInfo(path).completeBaseName();
    document.sourcePath = path;
    const auto suffix = QFileInfo(path).suffix().toLower();
    QString error;
    if (suffix == "txt") {
        const auto plain = readLocalDocument(path);
        document.format = plain.format;
        document.error = plain.error;
        document.html = "<pre>" + plain.text.toHtmlEscaped() + "</pre>";
        return document;
    }
    if (suffix == "md" || suffix == "markdown") {
        const auto bytes = readFile(path, maxTextBytes, error);
        if (!error.isEmpty()) { document.error = error; return document; }
        const auto text = decodeUtf8(bytes, error);
        if (!error.isEmpty()) { document.error = error; return document; }
        QTextDocument markdown;
        markdown.setMarkdown(text);
        document.format = "Markdown";
        document.html = safeFormattedHtml(markdown.toHtml());
        return document;
    }
    if (suffix == "html" || suffix == "htm" || suffix == "xhtml") {
        const auto bytes = readFile(path, maxTextBytes, error);
        if (!error.isEmpty()) { document.error = error; return document; }
        const auto html = decodeUtf8(bytes, error);
        if (!error.isEmpty()) { document.error = error; return document; }
        document.format = "HTML";
        document.html = safeFormattedHtml(html);
        return document;
    }
    if (suffix == "epub") {
        const auto bytes = readFile(path, maxSourceBytes, error);
        if (!error.isEmpty()) { document.error = error; return document; }
        const auto files = readZip(bytes, error);
        if (!error.isEmpty()) { document.error = error; return document; }
        const auto containerText = QString::fromUtf8(files.value("META-INF/container.xml"));
        const QRegularExpression rootfile(R"(<rootfile\b[^>]*>)", QRegularExpression::CaseInsensitiveOption);
        const auto rootMatch = rootfile.match(containerText);
        const auto opfPath = rootMatch.hasMatch() ? attribute(rootMatch.captured(), "full-path") : QString{};
        if (opfPath.isEmpty() || !safeArchivePath(opfPath) || !files.contains(opfPath)) {
            document.error = "The EPUB package document is missing or unsafe.";
            return document;
        }
        const auto opf = QString::fromUtf8(files.value(opfPath));
        const auto opfDirectory = QFileInfo(opfPath).path() == "." ? QString{} : QFileInfo(opfPath).path();
        QHash<QString, QString> manifest;
        auto items = QRegularExpression(R"(<item\b[^>]*>)", QRegularExpression::CaseInsensitiveOption).globalMatch(opf);
        while (items.hasNext()) {
            const auto tag = items.next().captured();
            const auto id = attribute(tag, "id");
            const auto href = attribute(tag, "href");
            if (!id.isEmpty() && !href.isEmpty()) manifest.insert(id, href);
        }
        auto refs = QRegularExpression(R"(<itemref\b[^>]*>)", QRegularExpression::CaseInsensitiveOption).globalMatch(opf);
        while (refs.hasNext()) {
            const auto href = manifest.value(attribute(refs.next().captured(), "idref"));
            const auto chapterPath = resolveRelative(opfDirectory, href);
            if (chapterPath.isEmpty() || !files.contains(chapterPath)) continue;
            FormattedChapter chapter;
            chapter.title = QFileInfo(chapterPath).completeBaseName();
            const auto base = QFileInfo(chapterPath).path() == "." ? QString{} : QFileInfo(chapterPath).path();
            chapter.html = embedLocalImages(safeFormattedHtml(QString::fromUtf8(files.value(chapterPath))), files, base);
            document.chapters.append(chapter);
            if (document.chapters.size() >= 400) break;
        }
        document.format = "EPUB";
        if (document.chapters.isEmpty()) document.error = "The EPUB did not contain readable chapters.";
        return document;
    }
    if (suffix == "pdf") {
        document.format = "PDF";
        if (!QFileInfo(path).isFile()) document.error = "Choose a regular local PDF.";
        return document;
    }
    document.error = "Formatted reading supports TXT, Markdown, HTML, EPUB and PDF.";
    return document;
}
