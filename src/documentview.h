#pragma once

#include "markdownrenderer.h"
#include "pdfexport.h"

#include <qlitehtmlwidget.h>

#include <QElapsedTimer>
#include <QScrollBar>
#include <QTimer>
#include <QUrl>


// The rendered document: Markdown made HTML and drawn by litehtml.
//
// Pictures are read from the disk, beside the document; links within it scroll, links to other
// Markdown files ask for them to be opened (openRequested), web links go to the browser, and
// anything else is opened only when the user says so.
class DocumentView : public QLiteHtmlWidget
{
    Q_OBJECT
public:
    static constexpr int defaultMaxTextWidth = 980;
    static constexpr double minZoom = 0.3;
    static constexpr double maxZoom = 5.0;
    static constexpr double zoomStep = 1.1;

    explicit DocumentView(QWidget *parent = nullptr);

    // `file` is where relative links and pictures are found; the place in the document is kept
    // when it is the one shown already
    void setMarkdown(const QByteArray &markdown, const QUrl &file);
    // a page to save, with this view's options and colours, from the text given: without the
    // ids that tie the view to the source
    QByteArray exportHtml(const QByteArray &markdown, const QUrl &file) const;

    void setRenderOptions(const MarkdownRenderer::Options &options);
    MarkdownRenderer::Options renderOptions() const { return m_options; }

    // the text column's width at most, in pixels; 0 for the whole window
    void setMaxTextWidth(int pixels);

    // larger by zoomStep for each step (smaller for a negative one), within minZoom and maxZoom
    void zoomBy(double steps);
    void setZoom(double factor);

    // The CSS of the document, with the palette's colours in it
    QString documentCss() const { return documentCss(palette()); }
    QString documentCss(const QPalette &palette) const;

    // Where something shown is in the source: the line its block starts on (from 0), and the
    // line the next block starts on, -1 when that is not known
    struct SourceRange
    {
        int line = -1;
        int nextLine = -1;
    };
    // the block at a height in the document (the scroll bar's units)
    SourceRange sourceAt(int documentY) const;
    // The selection's start and end in the text the view was drawn from (character positions),
    // found exactly from the runs of text that say where in the source they start; false when it
    // starts or ends in something not from the source (a list's number, a code block's header)
    bool selectionInSource(int *from, int *to) const;

    // the block where the mouse was pressed last: where a selection starts, or what the context
    // menu was asked for
    SourceRange pressedSource() const { return m_pressY < 0 ? SourceRange() : sourceAt(m_pressY); }

    // Source lines and heights in the document, between the blocks' starts in proportion: the
    // line (with its fraction) at a height, and the height of a line
    double lineAt(int documentY) const;
    int lineY(double line) const;
    // the line at the top of the view
    double topLine() const { return lineAt(verticalScrollBar()->value()); }

    const MarkdownRenderer::Map &map() const { return m_map; }
    // a document for printing, with this view's options: light colours whatever the theme, the
    // blocks' ids kept. From the text given, so that nothing needs drawing on screen first
    PdfExport::Document printDocument(const QByteArray &markdown, const QUrl &file) const;

    // A picture or style sheet the document asks for: a regular local file of a sane size, never
    // a device, a pipe or a file on another machine (on Windows that would send the user's
    // credentials to it)
    static QByteArray loadResource(const QUrl &url);
    // a file on this machine: not a URL with a host, nor a path that Windows takes for another
    // machine's (//host/share)
    static bool isLocalPath(const QUrl &url);

    void copy();

    // A thin bar drawn on the page while it scrolls, fading after, in place of the scroll bar (for
    // a finger, which scrolls the page itself). Only where OpenGL draws the page: a scroll bar
    // beside it, repainted with each step, has the whole window's image copied every time
    void setScrollIndicator(bool on);

signals:
    // drawn anew: the headings may have changed
    void rendered();
    void openRequested(const QString &path, const QString &fragment);
    // text was selected with the mouse
    void selectionMade();
    // clicked, not on a link, nothing selected
    void clicked();
    // "Go to Source" in the context menu
    void sourceRequested();
    // a code block's Copy link was clicked: its code is on the clipboard
    void codeCopied();

protected:
    void changeEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    friend class GlViewport;
    // the whole viewport drawn, from its background up (an OpenGL viewport keeps nothing between
    // two drawings)
    void paintWhole();
    bool m_glViewport = false;  // drawn by OpenGL, not into the window's image
    void drawScrollIndicator(QPainter *painter) const;
    // how much of the indicator shows: 1 while scrolling, down to 0 as it fades
    double indicatorOpacity() const;
    bool m_scrollIndicator = false;
    QElapsedTimer m_lastScroll;  // since the page last moved
    QTimer m_fadeTimer;  // a drawing for each frame of the fading
    QMetaObject::Connection m_scrolled;
    bool m_keepIndicator = false;  // the scroll position set back after drawing, not scrolled
    // the scroll bar drawn at most once in this long while the page scrolls by other means
    QTimer m_barTimer;
    bool m_barStepsSkipped = false;  // the page moved while the bar was left as it was

    // The Markdown made HTML and laid out again
    void renderMarkdown();
    // drawn again with the same text at the top
    void rerenderInPlace();
    void followLink(const QUrl &url);
    void showContextMenu(const QPoint &pos, const QUrl &url);
    int documentY(const QPoint &viewportPos) const;
    int blockY(qsizetype index) const;
    int documentHeight() const;

    // The two blocks (of m_byLine) a line or a height falls between, as lines and heights; the
    // top of the document and its end stand for blocks before the first and after the last
    struct Segment
    {
        double line0 = 0;
        int y0 = 0;
        double line1 = 0;
        int y1 = 0;
    };
    template<typename Before>
    Segment segment(Before before) const;

    MarkdownRenderer::Options m_options;
    QByteArray m_markdown;
    bool m_rendered = false;
    MarkdownRenderer::Map m_map;
    QList<qsizetype> m_byLine;  // of m_map.lines, those whose lines grow (not footnotes)
    int m_lineCount = 0;
    // The blocks' heights, all found in one walk through the document when first asked for,
    // until it is laid out again
    mutable QList<int> m_blockYs;
    mutable int m_layoutGeneration = -1;
    int m_pressY = -1;  // where the mouse was pressed last, in the document
    QPoint m_pressPos;
    QUrl m_hoveredLink;
    QUrl m_file;
    int m_maxTextWidth = defaultMaxTextWidth;
    int m_wheelDelta = 0;
    // a code block's scrollbar being dragged: its index, and where the mouse was
    int m_draggedScrollbar = -1;
    int m_dragX = 0;
    // a palette or font change waits for the others that come with it, and a hidden view for
    // being shown, to be drawn once
    bool m_restyleQueued = false;
    bool m_restyleOnShow = false;  // Ctrl+wheel, gathered to whole steps (a touchpad sends small ones)
};
