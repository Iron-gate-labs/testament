#include "localdocument.h"

#include <QFile>
#include <QGuiApplication>
#include <QList>
#include <QTemporaryDir>
#include <QTextStream>
#include <archive.h>
#include <archive_entry.h>

namespace {
bool writeFile(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

bool writeEpub(const QString &path, bool traversal) {
    archive *writer = archive_write_new();
    archive_write_set_format_zip(writer);
    if (archive_write_open_filename(writer, QFile::encodeName(path).constData()) != ARCHIVE_OK) {
        archive_write_free(writer);
        return false;
    }
    auto add = [&](const char *name, const QByteArray &bytes) {
        archive_entry *entry = archive_entry_new();
        archive_entry_set_pathname(entry, name);
        archive_entry_set_size(entry, bytes.size());
        archive_entry_set_filetype(entry, AE_IFREG);
        archive_entry_set_perm(entry, 0644);
        const bool ok = archive_write_header(writer, entry) == ARCHIVE_OK &&
            archive_write_data(writer, bytes.constData(), bytes.size()) == bytes.size();
        archive_entry_free(entry);
        return ok;
    };
    const QByteArray container =
        "<?xml version=\"1.0\"?><container><rootfiles>"
        "<rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/>"
        "</rootfiles></container>";
    const QByteArray opf =
        "<?xml version=\"1.0\"?><package><manifest>"
        "<item id=\"c1\" href=\"chapter.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "</manifest><spine><itemref idref=\"c1\"/></spine></package>";
    const QByteArray chapter =
        "<html><body><h1>Chapter One</h1><p>In the beginning.</p>"
        "<script>alert(1)</script></body></html>";
    bool ok = add("META-INF/container.xml", container) && add("OEBPS/content.opf", opf) &&
        add(traversal ? "../escape.xhtml" : "OEBPS/chapter.xhtml", chapter);
    archive_write_close(writer);
    archive_write_free(writer);
    return ok;
}

QByteArray minimalPdf() {
    const QList<QByteArray> objects{
        "1 0 obj<< /Type /Catalog /Pages 2 0 R >>endobj\n",
        "2 0 obj<< /Type /Pages /Kids [3 0 R] /Count 1 >>endobj\n",
        "3 0 obj<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 144] /Contents 4 0 R "
        "/Resources<< /Font<< /F1 5 0 R >> >> >>endobj\n",
        "4 0 obj<< /Length 48 >>stream\nBT /F1 18 Tf 40 80 Td (John 3:16 fixture) Tj ET\nendstream\nendobj\n",
        "5 0 obj<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>endobj\n"};
    QByteArray pdf = "%PDF-1.1\n";
    QList<int> offsets{0};
    for (const auto &object : objects) {
        offsets.append(pdf.size());
        pdf += object;
    }
    const int xref = pdf.size();
    pdf += "xref\n0 6\n0000000000 65535 f \n";
    for (int i = 1; i < offsets.size(); ++i)
        pdf += QByteArray::number(offsets[i]).rightJustified(10, '0') + " 00000 n \n";
    pdf += "trailer<< /Size 6 /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";
    return pdf;
}
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QTextStream out(stdout);
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    int failures = 0;
    auto check = [&](bool result, const char *label) {
        out << (result ? "PASS " : "FAIL ") << label << Qt::endl;
        failures += !result;
    };

    const auto textPath = temporary.filePath("note.txt");
    check(writeFile(textPath, "A personal study note.\n"), "write text fixture");
    const auto text = readLocalDocument(textPath);
    check(text.ok() && text.text.contains("personal study note"), "plain text import");

    const auto markdownPath = temporary.filePath("note.md");
    check(writeFile(markdownPath, "# Heading\n\nA **marked** paragraph.\n"), "write markdown fixture");
    const auto markdown = readLocalDocument(markdownPath);
    check(markdown.ok() && markdown.text.contains("Heading") && markdown.text.contains("marked"), "markdown import");

    const auto htmlPath = temporary.filePath("page.html");
    check(writeFile(htmlPath, "<html><body><p>Visible verse</p><script>steal()</script></body></html>"), "write html fixture");
    const auto html = readLocalDocument(htmlPath);
    check(html.ok() && html.text.contains("Visible verse") && !html.text.contains("steal"), "html import strips scripts");

    const auto epubPath = temporary.filePath("book.epub");
    check(writeEpub(epubPath, false), "write epub fixture");
    const auto epub = readLocalDocument(epubPath);
    check(epub.ok() && epub.text.contains("In the beginning") && !epub.text.contains("alert"), "epub import");

    const auto badEpub = temporary.filePath("bad.epub");
    check(writeEpub(badEpub, true), "write traversal epub fixture");
    check(!readLocalDocument(badEpub).ok(), "epub path traversal rejected");

    const auto pdfPath = temporary.filePath("page.pdf");
    check(writeFile(pdfPath, minimalPdf()), "write pdf fixture");
    const auto pdf = readLocalDocument(pdfPath);
    check(pdf.ok() && pdf.text.contains("John 3:16"), "pdf text extraction");

    const auto formattedMarkdown = readFormattedDocument(markdownPath);
    check(formattedMarkdown.ok() && formattedMarkdown.format == "Markdown" &&
          formattedMarkdown.html.contains("Heading") && formattedMarkdown.html.contains("marked") &&
          !formattedMarkdown.html.contains("<script"),
          "markdown formatted view keeps headings and emphasis");
    const auto formattedHtml = readFormattedDocument(htmlPath);
    check(formattedHtml.ok() && formattedHtml.html.contains("Visible verse") &&
          !formattedHtml.html.contains("steal") && !formattedHtml.html.contains("<script"),
          "html formatted view strips scripts");
    const auto formattedEpub = readFormattedDocument(epubPath);
    check(formattedEpub.ok() && formattedEpub.chapters.size() == 1 &&
          formattedEpub.chapters.first().html.contains("In the beginning") &&
          !formattedEpub.chapters.first().html.contains("alert"),
          "epub formatted view exposes chapters without scripts");
    check(!readFormattedDocument(badEpub).ok(), "formatted epub path traversal rejected");
    const auto formattedPdf = readFormattedDocument(pdfPath);
    check(formattedPdf.ok() && formattedPdf.format == "PDF", "pdf formatted view is identified separately from text extraction");

    check(!readLocalDocument(temporary.filePath("missing.exe")).ok(), "unsupported suffix rejected");
    return failures ? 1 : 0;
}
