#pragma once

#include "markdownrenderer.h"
#include "pdfexport.h"

#include <qlitehtmlwidget.h>

#include <QScrollBar>
#include <QTimer>
#include <QUrl>

#include <map>
#include <memory>
#include <vector>

class QOpenGLTexture;
class QOpenGLTextureBlitter;
class ScrollIndicator;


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
    ~DocumentView() override;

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

    // a thin bar on the page while it scrolls, in place of the scroll bar (ScrollIndicator); only
    // where OpenGL draws the page
    void setScrollIndicator();

    // A pinch going on: the page shown larger by `factor` about `center` (in the viewport), from
    // what is drawn already; when `done`, the zoom made that much larger, laid out again, with the
    // same text under `center`
    void pinch(double factor, const QPoint &center, bool done);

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
    void updateViewport(const QRect &rect = QRect()) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    // the whole viewport drawn, from its background up (an OpenGL viewport keeps nothing between
    // two drawings)
    void paintWhole();
    bool m_glViewport = false;  // drawn by OpenGL, not into the window's image
    ScrollIndicator *m_indicator = nullptr;

    // The page drawn by OpenGL is drawn in strips kept as textures (tiles): a scroll puts those
    // drawn already on the screen, and draws only those coming into sight; a change draws again
    // those it touches. Those out of reach are let go, so that what is kept is a little more than
    // a screen's worth, however long the document. Each is drawn into a picture, uploaded, and the
    // picture let go: the GPU's copy is the only one.
    std::unique_ptr<QOpenGLTexture> drawTile(int index, qreal scale) const;
    std::map<int, std::unique_ptr<QOpenGLTexture>> m_tiles;  // by their place, in tileHeight steps
    // tiles let go outside a drawing (no OpenGL context then), deleted at the next
    std::vector<std::unique_ptr<QOpenGLTexture>> m_staleTiles;
    void dropTile(std::map<int, std::unique_ptr<QOpenGLTexture>>::iterator tile);
    void dropTiles();
    std::unique_ptr<QOpenGLTextureBlitter> m_blitter;
    void releaseOpenGL();
    QMetaObject::Connection m_contextGone;
    // what they were drawn for: another width, scale (device pixels) or sideways scroll draws all
    // of them again
    int m_tilesWidth = 0;
    qreal m_tilesScale = 0;
    int m_tilesScrollX = 0;
    double m_pinchFactor = 1;  // a pinch going on: the tiles shown this much larger
    QPoint m_pinchCenter;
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
