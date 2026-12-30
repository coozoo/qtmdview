#pragma once

#include "markdownrenderer.h"

#include <QPageSize>
#include <QPalette>
#include <QUrl>

#include <functional>

// A document to PDF, page by page, drawn by litehtml as on screen but on white paper.
//
// QLiteHtmlWidget::print() cuts the document every page height, through the middle of a line
// if that is where the page ends. Here a page ends where a block (a paragraph, an item, a row)
// starts, as far as the blocks' ids tell, and a heading is not left alone at the bottom of a page.
// The headings become the PDF's bookmarks (its outline), which a PDF viewer shows beside the
// pages: Qt has no way to write them, so they are added to the file Qt wrote.
namespace PdfExport
{
struct Options
{
    bool pageNumbers = true;
    QPageSize::PageSizeId pageSize = QPageSize::A4;

    static Options load();
    void save() const;
};

struct Document
{
    QByteArray body;  // MarkdownRenderer::toHtml(), with ids
    MarkdownRenderer::Map map;
    QString css;
    QString title;
    QUrl baseUrl;
    std::function<QByteArray(QUrl)> resources;
};

// The colours of paper: white, whatever the screen's are
QPalette paperPalette();

// false, and the reason, when the file cannot be written
bool write(const QString &path, const Document &document, const Options &options, QString *error);
}
