#include "pdfexport.h"

#include "textfile.h"

#include <container_qpainter.h>
#include <litehtml/master_css.h>

#include <QApplication>
#include <QBuffer>
#include <QPainter>
#include <QPalette>
#include <QPdfWriter>
#include <QSettings>

#include <algorithm>

namespace {

const int dpi = 96;  // CSS pixels are pixels of the page, as on screen
const int footerHeight = 28;
const int footerFontSize = 11;
const QColor footerColor(110, 110, 110);
const qreal bookmarkAbove = 4;  // points of room above a heading a bookmark goes to

// One document laid out for the page's width
struct Layout
{
    DocumentContainerContext context;
    DocumentContainer container;

    Layout(QPaintDevice *device, const QByteArray &html, const PdfExport::Document &document, int width, int height)
    {
        context.setMasterStyleSheet(QString::fromUtf8(litehtml::master_css));
        container.setPaintDevice(device);
        container.setDataCallback(document.resources);
        container.setPaletteCallback(&PdfExport::paperPalette);
        container.setDefaultFont(QApplication::font());
        // the folder of the document: qlitehtml puts a picture's path after it, as QLiteHtmlWidget::setUrl() does
        QUrl base = document.baseUrl;
        base.setFragment({});
        const QString path = base.path(QUrl::FullyEncoded);
        base.setPath(path.left((std::max)(path.lastIndexOf(u'/'), qsizetype(0))), QUrl::TolerantMode);
        container.setBaseUrl(base.toString(QUrl::FullyEncoded));
        container.setMediaType(DocumentContainer::MediaType::Print);
        container.setDocument(html, &context);
        container.render(width, height);
    }
};

struct Page
{
    int top = 0;
    int bottom = 0;
};

// Pages ending where blocks start: the last one that fits, unless that leaves the page less than
// a third full (a long code block or table is cut where the page ends). A heading at the end of a
// page goes to the next one, with what it heads.
QList<Page> paginate(int documentHeight, int pageHeight, QList<int> starts, const QList<int> &headings)
{
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());

    QList<Page> pages;
    int top = 0;
    while (top < documentHeight) {
        int bottom = top + pageHeight;
        if (bottom < documentHeight) {
            // the last start on this page, past its first third
            auto it = std::upper_bound(starts.cbegin(), starts.cend(), bottom);
            if (it != starts.cbegin() && *(it - 1) > top + pageHeight / 3) {
                --it;
                bottom = *it;
                // the block before it is a heading: it goes too
                if (it != starts.cbegin() && *(it - 1) > top + pageHeight / 3
                    && std::binary_search(headings.cbegin(), headings.cend(), *(it - 1)))
                    bottom = *(it - 1);
            }
        } else {
            bottom = documentHeight;
        }
        pages.append({top, bottom});
        top = bottom;
    }
    if (pages.isEmpty())
        pages.append({0, 0});
    return pages;
}

int pageOf(const QList<Page> &pages, int y)
{
    // the first page that ends below y
    const auto it = std::upper_bound(pages.cbegin(), pages.cend(), y,
                                     [](int value, const Page &page) { return value < page.bottom; });
    return it == pages.cend() ? int(pages.size()) - 1 : int(it - pages.cbegin());
}

// The PDF's bookmarks, one for each heading, nested as the headings are
struct Bookmark
{
    int level = 1;
    QString title;
    int page = 0;    // from 0
    qreal top = 0;   // in points from the bottom of the page, as PDF counts
};

QByteArray pdfText(const QString &text)
{
    // UTF-16 with its byte order mark, in hex: any script, nothing to escape
    QByteArray hex = "<FEFF";
    for (const QChar c : text)
        hex += QByteArray::number(c.unicode(), 16).rightJustified(4, '0').toUpper();
    return hex + '>';
}

// The number after `key` in `text`, from `from` on; -1 if there is none
long long numberAfter(const QByteArray &text, const QByteArray &key, qsizetype from = 0)
{
    qsizetype at = text.indexOf(key, from);
    if (at < 0)
        return -1;
    at += key.size();
    while (at < text.size() && (text.at(at) == ' ' || text.at(at) == '\r' || text.at(at) == '\n' || text.at(at) == '\t'))
        ++at;
    qsizetype end = at;
    while (end < text.size() && text.at(end) >= '0' && text.at(end) <= '9')
        ++end;
    return end > at ? text.mid(at, end - at).toLongLong() : -1;
}

// The bookmarks, added to the end of the PDF as an incremental update: new objects (the outline
// and a catalog that points to it), their cross-reference section, and a trailer that points back
// to Qt's. What Qt wrote stays as it is, byte for byte; without a page tree to be read (Qt writes
// a flat one) nothing is added.
bool addBookmarks(QByteArray &pdf, const QList<Bookmark> &bookmarks)
{
    if (bookmarks.isEmpty())
        return false;
    const auto object = [&pdf](long long id) -> QByteArray {
        const qsizetype start = pdf.indexOf("\n" + QByteArray::number(id) + " 0 obj");
        const qsizetype end = start < 0 ? -1 : pdf.indexOf("endobj", start);
        return end < 0 ? QByteArray() : pdf.mid(start, end - start);
    };

    const qsizetype trailerAt = pdf.lastIndexOf("trailer");
    const qsizetype startXrefAt = pdf.lastIndexOf("startxref");
    const long long previousXref = startXrefAt < 0 ? -1 : numberAfter(pdf, "startxref", startXrefAt);
    if (trailerAt < 0 || previousXref < 0)
        return false;
    const QByteArray trailer = pdf.mid(trailerAt);
    const long long size = numberAfter(trailer, "/Size");
    const long long root = numberAfter(trailer, "/Root");
    const long long info = numberAfter(trailer, "/Info");
    const QByteArray catalog = object(root);
    const QByteArray pagesObject = object(numberAfter(catalog, "/Pages"));
    const qsizetype kidsAt = pagesObject.indexOf("/Kids");
    if (size < 0 || catalog.isEmpty() || kidsAt < 0)
        return false;
    // the pages, in order: "[ 10 0 R 17 0 R ... ]"
    QList<long long> pages;
    const QList<QByteArray> words = pagesObject.mid(kidsAt + 5, pagesObject.indexOf(']', kidsAt) - kidsAt - 5)
                                        .replace('[', ' ').simplified().split(' ');
    for (qsizetype i = 0; i + 2 < words.size(); i += 3) {
        if (words.at(i + 2) != "R")
            return false;
        pages.append(words.at(i).toLongLong());
    }
    // the catalog's own entries, to be written again with the outline
    const qsizetype open = catalog.indexOf("<<");
    const qsizetype close = catalog.lastIndexOf(">>");
    if (pages.isEmpty() || open < 0 || close <= open)
        return false;
    const QByteArray catalogEntries = catalog.mid(open + 2, close - open - 2).trimmed();

    // the tree: each bookmark under the nearest one before it of a higher level
    const qsizetype count = bookmarks.size();
    const long long outlineId = size;
    const auto idOf = [outlineId](qsizetype i) { return outlineId + 1 + i; };
    QList<qsizetype> parent(count, -1), first(count, -1), last(count, -1), next(count, -1), previous(count, -1);
    QList<int> descendants(count, 0);
    qsizetype rootFirst = -1, rootLast = -1;
    QList<qsizetype> stack;
    for (qsizetype i = 0; i < count; ++i) {
        while (!stack.isEmpty() && bookmarks.at(stack.last()).level >= bookmarks.at(i).level)
            stack.removeLast();
        parent[i] = stack.isEmpty() ? -1 : stack.last();
        qsizetype &firstChild = parent[i] < 0 ? rootFirst : first[parent[i]];
        qsizetype &lastChild = parent[i] < 0 ? rootLast : last[parent[i]];
        if (firstChild < 0)
            firstChild = i;
        if (lastChild >= 0) {
            next[lastChild] = i;
            previous[i] = lastChild;
        }
        lastChild = i;
        for (qsizetype p = parent[i]; p >= 0; p = parent[p])
            ++descendants[p];
        stack.append(i);
    }

    QByteArray update = "\n";
    QList<qint64> offsets;
    const auto add = [&](long long id, const QByteArray &body) {
        offsets.append(pdf.size() + update.size());
        update += QByteArray::number(id) + " 0 obj\n" + body + "\nendobj\n";
    };
    add(outlineId, "<<\n/Type /Outlines\n/First " + QByteArray::number(idOf(rootFirst)) + " 0 R\n/Last "
                       + QByteArray::number(idOf(rootLast)) + " 0 R\n/Count " + QByteArray::number(count) + "\n>>");
    for (qsizetype i = 0; i < count; ++i) {
        const Bookmark &b = bookmarks.at(i);
        const long long page = pages.value(std::clamp(b.page, 0, int(pages.size()) - 1));
        QByteArray body = "<<\n/Title " + pdfText(b.title) + "\n/Parent "
            + QByteArray::number(parent[i] < 0 ? outlineId : idOf(parent[i])) + " 0 R\n/Dest ["
            + QByteArray::number(page) + " 0 R /XYZ null " + QByteArray::number(qRound(b.top)) + " null]\n";
        if (previous[i] >= 0)
            body += "/Prev " + QByteArray::number(idOf(previous[i])) + " 0 R\n";
        if (next[i] >= 0)
            body += "/Next " + QByteArray::number(idOf(next[i])) + " 0 R\n";
        if (first[i] >= 0) {
            body += "/First " + QByteArray::number(idOf(first[i])) + " 0 R\n/Last " + QByteArray::number(idOf(last[i]))
                + " 0 R\n/Count " + QByteArray::number(descendants[i]) + "\n";
        }
        add(idOf(i), body + ">>");
    }
    const long long catalogId = idOf(count);
    add(catalogId, "<<\n" + catalogEntries + "\n/Outlines " + QByteArray::number(outlineId)
                       + " 0 R\n/PageMode /UseOutlines\n>>");

    const qint64 xrefAt = pdf.size() + update.size();
    update += "xref\n" + QByteArray::number(outlineId) + ' ' + QByteArray::number(offsets.size()) + '\n';
    for (const qint64 offset : std::as_const(offsets))
        update += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
    update += "trailer\n<<\n/Size " + QByteArray::number(catalogId + 1) + "\n/Root " + QByteArray::number(catalogId)
        + " 0 R\n";
    if (info >= 0)
        update += "/Info " + QByteArray::number(info) + " 0 R\n";
    const qsizetype idAt = trailer.indexOf("/ID");
    if (idAt >= 0)
        update += trailer.mid(idAt, trailer.indexOf(']', idAt) - idAt + 1) + '\n';
    update += "/Prev " + QByteArray::number(previousXref) + "\n>>\nstartxref\n" + QByteArray::number(xrefAt)
        + "\n%%EOF\n";
    pdf += update;
    return true;
}

} // namespace

PdfExport::Options PdfExport::Options::load()
{
    QSettings settings;
    Options options;
    options.pageNumbers = settings.value(QStringLiteral("pdf/pageNumbers"), true).toBool();
    options.pageSize = QPageSize::PageSizeId(settings.value(QStringLiteral("pdf/pageSize"), int(QPageSize::A4)).toInt());
    return options;
}

void PdfExport::Options::save() const
{
    QSettings settings;
    settings.setValue(QStringLiteral("pdf/pageNumbers"), pageNumbers);
    settings.setValue(QStringLiteral("pdf/pageSize"), int(pageSize));
}

QPalette PdfExport::paperPalette()
{
    QPalette palette;
    palette.setColor(QPalette::Base, Qt::white);
    palette.setColor(QPalette::Window, Qt::white);
    palette.setColor(QPalette::Text, Qt::black);
    palette.setColor(QPalette::WindowText, Qt::black);
    palette.setColor(QPalette::Link, QColor(0x09, 0x69, 0xda));
    palette.setColor(QPalette::Highlight, QColor(0xff, 0xe0, 0x82));
    palette.setColor(QPalette::HighlightedText, Qt::black);
    return palette;
}

bool PdfExport::write(const QString &path, const Document &document, const Options &options, QString *error)
{
    // made in memory, bookmarks and all, and only then written: a failure leaves the file that
    // was there as it was, and is told
    QBuffer buffer;
    if (!buffer.open(QIODevice::WriteOnly)) {
        if (error)
            *error = buffer.errorString();
        return false;
    }
    QPdfWriter writer(&buffer);
    writer.setResolution(dpi);
    writer.setPageSize(QPageSize(options.pageSize));
    writer.setPageMargins(QMarginsF(15, 15, 15, 12), QPageLayout::Millimeter);
    writer.setTitle(document.title);
    writer.setCreator(QApplication::applicationDisplayName());

    QPainter painter;
    if (!painter.begin(&writer)) {
        if (error)
            *error = QCoreApplication::translate("PdfExport", "The PDF could not be made.");
        return false;
    }
    const QRect paper = writer.pageLayout().paintRectPixels(dpi);
    const int width = paper.width();
    const int pageHeight = paper.height() - (options.pageNumbers ? footerHeight : 0);

    // the document, and where its blocks and headings start, all found in one walk through it
    const QByteArray html = MarkdownRenderer::page(document.body, document.title, document.css);
    Layout layout(&writer, html, document, width, pageHeight);
    QStringList ids;
    for (const MarkdownRenderer::SourceLine &line : document.map.lines)
        ids.append(line.id);
    for (const MarkdownRenderer::Heading &heading : document.map.headings)
        ids.append(heading.id);
    ids.removeDuplicates();  // most headings are blocks too; with all found, the walk ends early
    const QHash<QString, int> found = layout.container.anchorYs(ids);
    QList<int> starts;
    for (const MarkdownRenderer::SourceLine &line : document.map.lines)
        starts.append(found.value(line.id, -1));
    QList<int> headingTops;
    for (const MarkdownRenderer::Heading &heading : document.map.headings)
        headingTops.append(found.value(heading.id, -1));
    QList<int> sortedHeadings = headingTops;
    std::sort(sortedHeadings.begin(), sortedHeadings.end());
    const QList<Page> pages = paginate(layout.container.documentHeight(), pageHeight, starts, sortedHeadings);

    const int total = int(pages.size());
    QFont footerFont = QApplication::font();
    footerFont.setPixelSize(footerFontSize);
    for (qsizetype i = 0; i < pages.size(); ++i) {
        const Page &page = pages.at(i);
        if (i > 0)
            writer.newPage();
        const QRect clip(0, 0, width, page.bottom - page.top);
        painter.save();
        painter.setClipRect(clip);
        layout.container.setScrollPosition(QPoint(0, page.top));
        layout.container.draw(&painter, clip);
        painter.restore();
        if (options.pageNumbers) {
            painter.setFont(footerFont);
            painter.setPen(footerColor);
            painter.drawText(QRect(0, paper.height() - footerHeight, width, footerHeight),
                             Qt::AlignHCenter | Qt::AlignBottom, QStringLiteral("%1 / %2").arg(i + 1).arg(total));
        }
    }
    painter.end();

    // where each heading is: its page, and its height there in points from the bottom
    const QRectF paperPoints = writer.pageLayout().fullRect(QPageLayout::Point);
    const qreal marginTop = writer.pageLayout().margins(QPageLayout::Point).top();
    QList<Bookmark> bookmarks;
    for (qsizetype i = 0; i < document.map.headings.size(); ++i) {
        const int y = headingTops.at(i);
        if (y < 0)
            continue;
        const int page = pageOf(pages, y);
        const qreal top = paperPoints.height() - marginTop - (y - pages.at(page).top) * 72.0 / dpi;
        const MarkdownRenderer::Heading &heading = document.map.headings.at(i);
        bookmarks.append({heading.level, heading.text, page, top + bookmarkAbove});
    }
    QByteArray &pdf = buffer.buffer();
    buffer.close();
    addBookmarks(pdf, bookmarks);  // without them, if the PDF is not as expected: still a PDF
    return TextFile::write(path, pdf, error);
}
