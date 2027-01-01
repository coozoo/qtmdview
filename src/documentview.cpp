#include "documentview.h"

#include "appearance.h"
#include "glsurface.h"
#include "icons.h"
#include "scrollindicator.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLTexture>
#include <QOpenGLTextureBlitter>
#include <QOpenGLWidget>
#include <QPainter>
#include <QPalette>
#include <QScopedValueRollback>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#if defined(__GLIBC__) || defined(Q_OS_ANDROID)
#include <malloc.h>
#endif
#include <cmath>
#include <utility>

namespace {

const qint64 maxResourceSize = 64 * 1024 * 1024;
const int wheelStep = 120;  // QWheelEvent's angle for one notch
const int wheelPixels = 48;  // how far a code block scrolls sideways for one notch
const int tileHeight = 128;  // in the viewport's pixels
const int tilesKeptAround = 1;  // above and below those in sight

// A scroll bar drawn with each step has the whole window's image copied each time (it is beside
// the OpenGL page): drawn this often at most, the page itself moving with every step
const int scrollBarFrameMs = 50;

// Memory freed with the last document (its pictures above all) given back to the system: the
// allocator keeps it otherwise, for the program to use again, and the program looked as large as
// with the largest document it had shown
void releaseFreedMemory()
{
#if defined(__GLIBC__)
    malloc_trim(0);
#elif defined(Q_OS_ANDROID) && defined(M_PURGE)
    mallopt(M_PURGE, 0);
#endif
}

bool isMarkdownFile(const QString &path)
{
    return MarkdownRenderer::fileSuffixes().contains(QFileInfo(path).suffix().toLower());
}

bool sameOptions(const MarkdownRenderer::Options &a, const MarkdownRenderer::Options &b)
{
    return a.rawHtml == b.rawHtml && a.github == b.github && a.frontMatter == b.frontMatter;
}

// the style sheet with its @name@ marks, read once
const QString &cssTemplate()
{
    static const QString css = [] {
        QFile file(QStringLiteral(":/css/markdown.css"));
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    }();
    return css;
}

} // namespace

DocumentView::DocumentView(QWidget *parent)
    : QLiteHtmlWidget(parent)
{
    if (GlSurface::enabled()) {
        setViewport(new GlSurface([this] { paintWhole(); }));
        // (litehtml's painter wiped the page's own background, past the end of a short document;
        // paintWhole fills it)
        viewport()->setAutoFillBackground(false);
        m_glViewport = true;
    }
    if (m_glViewport) {
        // A step of a scroll is drawn; the bar is then left as it is (its updates off, from right
        // after it was drawn, when nothing is waiting to be drawn: a bar with its updates off is
        // skipped, its place left blank) until the time is up, and drawn again where it is then
        m_barTimer.setSingleShot(true);
        m_barTimer.setInterval(scrollBarFrameMs);
        connect(&m_barTimer, &QTimer::timeout, this, [this] {
            // drawn again only when a step was left out: setUpdatesEnabled(true) draws it anyway
            if (std::exchange(m_barStepsSkipped, false))
                verticalScrollBar()->setUpdatesEnabled(true);
            else {
                // what setUpdatesEnabled(false) set, without its repaint
                verticalScrollBar()->setAttribute(Qt::WA_UpdatesDisabled, false);
                verticalScrollBar()->setAttribute(Qt::WA_ForceUpdatesDisabled, false);
            }
        });
        verticalScrollBar()->installEventFilter(this);
        connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
            // not where the indicator stands in for it, nor while its slider is dragged
            if (!verticalScrollBar()->isVisible() || verticalScrollBar()->isSliderDown())
                return;
            if (m_barTimer.isActive())
                m_barStepsSkipped = true;
            else
                m_barTimer.start();
        });
        // the slider follows the mouse that drags it
        connect(verticalScrollBar(), &QScrollBar::sliderPressed, this, [this] {
            m_barTimer.stop();
            m_barStepsSkipped = false;
            verticalScrollBar()->setUpdatesEnabled(true);
        });
    }
    // the selection under text that keeps its colour: a highlight it reads well over
    Appearance::useReadableSelection(this);
    setResourceHandler(&DocumentView::loadResource);
    connect(this, &QLiteHtmlWidget::linkClicked, this, &DocumentView::followLink);
    // the name of a link's target, where the mouse is over one, as a browser shows it
    connect(this, &QLiteHtmlWidget::linkHighlighted, this, [this](const QUrl &url) {
        m_hoveredLink = url;
        if (url.scheme() == QStringLiteral("qtmdview"))
            setToolTip(tr("Copy the code"));
        else
            setToolTip(url.isEmpty() ? QString() : url.toDisplayString());
    });
    connect(this, &QLiteHtmlWidget::contextMenuRequested, this,
            [this](const QPoint &pos, const QUrl &url, const QUrl &) { showContextMenu(pos, url); });
}

void DocumentView::setMarkdown(const QByteArray &markdown, const QUrl &file)
{
    const bool sameFile = file == m_file && m_rendered;
    m_markdown = markdown;
    m_file = file;
    if (sameFile) {
        // QLiteHtmlWidget goes to the top with a new text; an edit or a reload should not move it
        const int position = verticalScrollBar()->value();
        const QScopedValueRollback keep(m_keepIndicator, true);
        renderMarkdown();
        verticalScrollBar()->setValue(position);
    } else {
        renderMarkdown();
        releaseFreedMemory();
    }
}

void DocumentView::setRenderOptions(const MarkdownRenderer::Options &options)
{
    if (sameOptions(options, m_options))
        return;
    m_options = options;
    rerenderInPlace();
}

void DocumentView::setMaxTextWidth(int pixels)
{
    if (pixels == m_maxTextWidth)
        return;
    m_maxTextWidth = pixels;
    rerenderInPlace();
}

void DocumentView::zoomBy(double steps)
{
    setZoom(zoomFactor() * std::pow(zoomStep, steps));
}

void DocumentView::setZoom(double factor)
{
    // a setting may hold anything: not a number, 0, negative
    setZoomFactor(std::isfinite(factor) ? std::clamp(factor, minZoom, maxZoom) : 1.0);
}

void DocumentView::rerenderInPlace()
{
    if (!m_rendered) {
        renderMarkdown();
        return;
    }
    // the same text at the top, though the blocks above it grew or shrank
    const double line = topLine();
    const QScopedValueRollback keep(m_keepIndicator, true);
    renderMarkdown();
    verticalScrollBar()->setValue(lineY(line));
}

QString DocumentView::documentCss(const QPalette &pal) const
{
    QString css = cssTemplate();
    const QColor base = pal.color(QPalette::Base);
    const QColor text = pal.color(QPalette::Text);
    const bool dark = base.lightness() < text.lightness();
    // shades of the background, a little toward the text: for code, table lines and stripes
    auto mix = [&](double amount) {
        return QColor::fromRgbF(base.redF() + (text.redF() - base.redF()) * amount,
                                base.greenF() + (text.greenF() - base.greenF()) * amount,
                                base.blueF() + (text.blueF() - base.blueF()) * amount);
    };
    const QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);

    const QList<std::pair<QString, QString>> values = {
        {QStringLiteral("base"), base.name()},
        {QStringLiteral("text"), text.name()},
        {QStringLiteral("muted"), mix(0.6).name()},
        {QStringLiteral("border"), mix(dark ? 0.25 : 0.15).name()},
        {QStringLiteral("codebg"), mix(dark ? 0.1 : 0.05).name()},
        {QStringLiteral("altbg"), mix(dark ? 0.05 : 0.025).name()},
        {QStringLiteral("link"), pal.color(QPalette::Link).name()},
        {QStringLiteral("highlight"), pal.color(QPalette::Highlight).name()},
        {QStringLiteral("highlightedtext"), pal.color(QPalette::HighlightedText).name()},
        {QStringLiteral("monospace"), QStringLiteral("\"%1\", monospace").arg(fixed.family())},
        {QStringLiteral("fontfamily"), QStringLiteral("\"%1\", sans-serif").arg(font().family())},
        {QStringLiteral("fontsize"), QString::number((std::max)(QFontInfo(font()).pixelSize(), 10) + 2)},
        {QStringLiteral("maxwidth"), m_maxTextWidth > 0 ? QStringLiteral("%1px").arg(m_maxTextWidth)
                                                        : QStringLiteral("none")},
    };
    for (const auto &[name, value] : values)
        css.replace(u'@' + name + u'@', value);
    return css;
}

void DocumentView::renderMarkdown()
{
    const QByteArray body = MarkdownRenderer::toHtml(m_markdown, m_options, &m_map);
    m_byLine.clear();
    for (qsizetype i = 0; i < m_map.lines.size(); ++i) {
        if (m_byLine.isEmpty() || m_map.lines.at(i).line > m_map.lines.at(m_byLine.last()).line)
            m_byLine.append(i);
    }
    m_lineCount = int(m_markdown.count('\n')) + 1;
    m_blockYs.clear();
    setUrl(m_file);
    setHtml(QString::fromUtf8(MarkdownRenderer::page(body, QFileInfo(m_file.toLocalFile()).fileName(), documentCss())));
    m_rendered = true;
    emit rendered();
}

PdfExport::Document DocumentView::printDocument(const QByteArray &markdown, const QUrl &file) const
{
    // paper is white, whatever the screen is
    PdfExport::Document document;
    document.body = MarkdownRenderer::toHtml(markdown, m_options, &document.map);
    document.css = documentCss(PdfExport::paperPalette());
    document.title = QFileInfo(file.toLocalFile()).completeBaseName();
    document.baseUrl = file;
    document.resources = &DocumentView::loadResource;
    return document;
}

QByteArray DocumentView::exportHtml(const QByteArray &markdown, const QUrl &file) const
{
    return MarkdownRenderer::page(MarkdownRenderer::toHtml(markdown, m_options),
                                  QFileInfo(file.toLocalFile()).fileName(), documentCss());
}

bool DocumentView::isLocalPath(const QUrl &url)
{
    if (!url.isLocalFile() || !url.host().isEmpty())
        return false;
    // file:////host/share and file:///\\host: on Windows a path to another machine
    const QString path = QDir::fromNativeSeparators(url.toLocalFile());
    return !path.startsWith(QStringLiteral("//")) && !path.startsWith(QStringLiteral("/\\"));
}

DocumentView::SourceRange DocumentView::sourceAt(int y) const
{
    // the last block that starts above y; the blocks are in the order they are drawn, so their
    // places only grow
    qsizetype low = 0;
    qsizetype high = m_map.lines.size();
    while (low < high) {
        const qsizetype middle = (low + high) / 2;
        if (blockY(middle) <= y)
            low = middle + 1;
        else
            high = middle;
    }
    if (low == 0)
        return m_map.lines.isEmpty() ? SourceRange() : SourceRange{0, m_map.lines.first().line};
    SourceRange range{m_map.lines.at(low - 1).line, -1};
    // footnotes are drawn at the end, wherever they are written
    if (low < m_map.lines.size() && m_map.lines.at(low).line > range.line)
        range.nextLine = m_map.lines.at(low).line;
    return range;
}

int DocumentView::blockY(qsizetype index) const
{
    // measured again after each layout, whatever caused it (a new text, a width, the zoom, a
    // theme's fonts): litehtml counts them
    if (layoutGeneration() != m_layoutGeneration || m_blockYs.size() != m_map.lines.size()) {
        m_layoutGeneration = layoutGeneration();
        // all of them in one walk: litehtml would walk the whole document for each
        QStringList ids;
        ids.reserve(m_map.lines.size());
        for (const MarkdownRenderer::SourceLine &line : m_map.lines)
            ids.append(line.id);
        const QHash<QString, int> found = anchorYs(ids);
        m_blockYs.resize(m_map.lines.size());
        int previous = 0;
        for (qsizetype i = 0; i < m_map.lines.size(); ++i) {
            // one not found stays where the one before it is: the places only grow
            previous = (std::max)(previous, found.value(m_map.lines.at(i).id, previous));
            m_blockYs[i] = previous;
        }
    }
    return m_blockYs.at(index);
}

int DocumentView::documentHeight() const
{
    return verticalScrollBar()->maximum() + int(viewport()->height() / zoomFactor());
}

template<typename Before>
DocumentView::Segment DocumentView::segment(Before before) const
{
    // the first block that is not before the place
    qsizetype low = 0;
    qsizetype high = m_byLine.size();
    while (low < high) {
        const qsizetype middle = (low + high) / 2;
        if (before(m_byLine.at(middle)))
            low = middle + 1;
        else
            high = middle;
    }
    Segment s;
    if (low > 0) {
        s.line0 = m_map.lines.at(m_byLine.at(low - 1)).line;
        s.y0 = blockY(m_byLine.at(low - 1));
    }
    if (low < m_byLine.size()) {
        s.line1 = m_map.lines.at(m_byLine.at(low)).line;
        s.y1 = blockY(m_byLine.at(low));
    } else {
        s.line1 = m_lineCount;
        s.y1 = documentHeight();
    }
    return s;
}

double DocumentView::lineAt(int y) const
{
    const Segment s = segment([&](qsizetype index) { return blockY(index) <= y; });
    if (s.y1 <= s.y0)
        return s.line0;
    return s.line0 + (s.line1 - s.line0) * std::clamp(double(y - s.y0) / (s.y1 - s.y0), 0.0, 1.0);
}

int DocumentView::lineY(double line) const
{
    const Segment s = segment([&](qsizetype index) { return m_map.lines.at(index).line <= line; });
    if (s.line1 <= s.line0)
        return s.y0;
    return s.y0 + qRound((s.y1 - s.y0) * std::clamp((line - s.line0) / (s.line1 - s.line0), 0.0, 1.0));
}

bool DocumentView::selectionInSource(int *from, int *to) const
{
    const QString attribute = QStringLiteral("data-src");
    const auto start = selectionAnchor(attribute, false);
    const auto end = selectionAnchor(attribute, true);
    bool okStart = false;
    bool okEnd = false;
    const qsizetype startByte = start.value.toLongLong(&okStart);
    const qsizetype endByte = end.value.toLongLong(&okEnd);
    if (start.offset < 0 || end.offset < 0 || !okStart || !okEnd || startByte > m_markdown.size()
        || endByte > m_markdown.size())
        return false;
    // the runs' places are in bytes of the UTF-8 text; the source's in characters
    const auto characters = [this](qsizetype bytes) { return int(QString::fromUtf8(m_markdown.constData(), bytes).size()); };
    *from = characters(startByte) + start.offset;
    *to = characters(endByte) + end.offset;
    return *from <= *to;
}

void DocumentView::copy()
{
    const QString text = selectedText();
    if (!text.isEmpty())
        QApplication::clipboard()->setText(text);
}

int DocumentView::documentY(const QPoint &viewportPos) const
{
    return verticalScrollBar()->value() + int(viewportPos.y() / zoomFactor());
}

void DocumentView::showContextMenu(const QPoint &pos, const QUrl &url)
{
    QMenu menu(this);
    if (!url.isEmpty()) {
        menu.addAction(tr("&Open Link"), this, [this, url] { followLink(url); });
        menu.addAction(tr("Copy Link &Address"), this,
                       [url] { QApplication::clipboard()->setText(url.toDisplayString()); });
        menu.addSeparator();
    }
    QAction *copyAction = menu.addAction(Icons::named(QStringLiteral("edit-copy")), tr("&Copy"), this,
                                         &DocumentView::copy);
    copyAction->setShortcut(QKeySequence::Copy);
    copyAction->setEnabled(!selectedText().isEmpty());
    // the place clicked, when nothing is selected
    if (selectedText().isEmpty())
        m_pressY = documentY(pos);
    menu.addAction(tr("Go to &Source"), this, &DocumentView::sourceRequested);
    menu.exec(viewport()->mapToGlobal(pos));
}

void DocumentView::followLink(const QUrl &url)
{
    // a code block's Copy link (MarkdownRenderer): the code as written, not as drawn
    if (url.scheme() == QStringLiteral("qtmdview")) {
        const QString path = url.path();
        bool ok = false;
        const int index = path.startsWith(QStringLiteral("copy/")) ? path.mid(5).toInt(&ok) : -1;
        if (ok && index >= 0 && index < m_map.codeBlocks.size()) {
            QApplication::clipboard()->setText(m_map.codeBlocks.at(index));
            emit codeCopied();
        }
        return;
    }

    QUrl target = url;
    target.setFragment({});
    QUrl current = m_file;
    current.setFragment({});

    // within this document
    if (target.isEmpty() || target == current) {
        scrollToAnchor(url.fragment(QUrl::FullyDecoded));
        return;
    }
    // another Markdown file: shown here
    if (isLocalPath(target) && isMarkdownFile(target.toLocalFile())) {
        emit openRequested(target.toLocalFile(), url.fragment(QUrl::FullyDecoded));
        return;
    }
    // The web goes to the browser. Anything else a document links to (a program, a script, a
    // file on another machine, a scheme some program has claimed) is opened only when the user
    // has seen what it is and said so.
    const QString scheme = url.scheme().toLower();
    const bool web = scheme == QStringLiteral("http") || scheme == QStringLiteral("https")
        || scheme == QStringLiteral("mailto");
    if (!web) {
        QMessageBox box(QMessageBox::Question, tr("Open Link"),
                        tr("The document links to:\n\n%1\n\nOpen it with the program the system has for it?")
                            .arg(url.toDisplayString(QUrl::PreferLocalFile)),
                        QMessageBox::Open | QMessageBox::Cancel, this);
        box.setTextFormat(Qt::PlainText);
        box.setDefaultButton(QMessageBox::Cancel);
        if (box.exec() != QMessageBox::Open)
            return;
    }
    if (!QDesktopServices::openUrl(url)) {
        QMessageBox box(QMessageBox::Warning, tr("Open Link"),
                        tr("Nothing on this system opens:\n\n%1").arg(url.toDisplayString(QUrl::PreferLocalFile)),
                        QMessageBox::Ok, this);
        box.setTextFormat(Qt::PlainText);
        box.exec();
    }
}

QByteArray DocumentView::loadResource(const QUrl &url)
{
    // Files only. Pictures from the web would have to come without holding up the drawing, which
    // QLiteHtmlWidget's handler cannot do yet.
    if (!isLocalPath(url))
        return {};
    const QString path = url.toLocalFile();
    // a regular file: /dev/zero, a pipe or a socket would never end
    const QFileInfo info(path);
    if (!info.isFile() || info.size() > maxResourceSize)
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.read(maxResourceSize);
}

void DocumentView::changeEvent(QEvent *event)
{
    QLiteHtmlWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        Appearance::useReadableSelection(this);
    // A theme switched from light to dark (or the font changed): the colours follow. Changing
    // the style sends several of these at once; the view is drawn once after them, and a hidden
    // one when it is shown.
    if ((event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange) && m_rendered
        && !m_restyleQueued) {
        m_restyleQueued = true;
        QTimer::singleShot(0, this, [this] {
            m_restyleQueued = false;
            if (isVisible())
                rerenderInPlace();
            else
                m_restyleOnShow = true;
        });
    }
}

void DocumentView::showEvent(QShowEvent *event)
{
    QLiteHtmlWidget::showEvent(event);
    if (m_restyleOnShow) {
        m_restyleOnShow = false;
        rerenderInPlace();
    }
}

bool DocumentView::viewportEvent(QEvent *event)
{
    // an OpenGL viewport draws itself (paintWhole), also when Qt does not ask for it
    // with a paint event (after a resize)
    if (m_glViewport) {
        if (event->type() == QEvent::Paint)
            return false;
        // the view lays out for the new size, and the viewport makes its surface that size: the
        // scroll area keeps a resize to itself, and the surface kept the size it was made with
        if (event->type() == QEvent::Resize) {
            QLiteHtmlWidget::viewportEvent(event);
            return false;
        }
    }
    return QLiteHtmlWidget::viewportEvent(event);
}

void DocumentView::paintWhole()
{
    const QRect all = viewport()->rect();
    const qreal scale = viewport()->devicePixelRatioF();
    const int scrollX = horizontalScrollBar()->value();
    m_staleTiles.clear();  // (the context is current now)
    if (all.width() != m_tilesWidth || scale != m_tilesScale || scrollX != m_tilesScrollX) {
        m_tiles.clear();
        m_tilesWidth = all.width();
        m_tilesScale = scale;
        m_tilesScrollX = scrollX;
    }
    // the page's top on a whole device pixel: the tiles drawn on the screen's pixels exactly
    const double top = std::round(verticalScrollBar()->value() * zoomFactor() * scale) / scale;
    // in a pinch, the part of the page shown about its centre, larger or smaller
    const double pinch = m_pinchFactor;
    const QPointF center = m_pinchCenter;
    const int first = (std::max)(0, int((top + center.y() - center.y() / pinch) / tileHeight));
    // none past the document's end
    const int lastOfPage = int(std::ceil(documentHeight() * zoomFactor() / tileHeight));
    const int last = (std::min)(lastOfPage, int((top + center.y() + (all.height() - center.y()) / pinch) / tileHeight));
    for (auto it = m_tiles.begin(); it != m_tiles.end();) {
        if (it->first < first - tilesKeptAround || it->first > last + tilesKeptAround)
            it = m_tiles.erase(it);
        else
            ++it;
    }

    QOpenGLFunctions *gl = QOpenGLContext::currentContext()->functions();
    const QColor base = viewport()->palette().color(QPalette::Base);
    gl->glClearColor(base.redF(), base.greenF(), base.blueF(), 1);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    gl->glDisable(GL_BLEND);
    if (!m_blitter) {
        m_blitter = std::make_unique<QOpenGLTextureBlitter>();
        if (!m_blitter->create()) {
            // no tiles then: the page drawn whole each time, as before them
            m_blitter.reset();
            QPaintEvent whole(all);
            QLiteHtmlWidget::paintEvent(&whole);
            return;
        }
        // Qt may make the viewport a new context (Android's lost after the program was in the
        // background, another window): what belongs to the old one goes with it
        m_contextGone = connect(QOpenGLContext::currentContext(), &QOpenGLContext::aboutToBeDestroyed, this,
                                &DocumentView::releaseOpenGL);
    }
    const QRect target(QPoint(), all.size() * scale);
    m_blitter->bind();
    for (int index = first; index <= last; ++index) {
        auto it = m_tiles.find(index);
        if (it == m_tiles.end()) {
            // in a pinch, only those drawn already: zoomed far out, the part shown is many screens
            // tall, and all of it is drawn again at the new zoom anyway
            if (pinch != 1)
                continue;
            it = m_tiles.emplace(index, drawTile(index, scale)).first;
        }
        // where it goes, made larger about the pinch's centre, in device pixels
        const QRectF place(0, index * tileHeight - top, all.width(), tileHeight);
        const QRectF shown((place.topLeft() - center) * pinch + center, place.size() * pinch);
        const QRectF device(shown.topLeft() * scale, shown.size() * scale);
        m_blitter->blit(it->second->textureId(), QOpenGLTextureBlitter::targetTransform(device, target),
                        QOpenGLTextureBlitter::OriginTopLeft);
    }
    m_blitter->release();

    if (m_indicator) {
        QPainter painter(viewport());
        m_indicator->draw(&painter);
    }
}

std::unique_ptr<QOpenGLTexture> DocumentView::drawTile(int index, qreal scale) const
{
    // opaque: text drawn on it can be antialiased by subpixels where the system does that
    QImage tile(QSize(viewport()->width(), tileHeight) * scale, QImage::Format_RGB32);
    tile.setDevicePixelRatio(scale);
    tile.fill(viewport()->palette().color(QPalette::Base));
    {
        QPainter painter(&tile);
        const_cast<DocumentView *>(this)->drawPage(&painter, index * tileHeight, tileHeight);
    }
    auto texture = std::make_unique<QOpenGLTexture>(tile, QOpenGLTexture::DontGenerateMipMaps);
    texture->setMinMagFilters(QOpenGLTexture::Linear, QOpenGLTexture::Linear);
    texture->setWrapMode(QOpenGLTexture::ClampToEdge);
    return texture;
}

void DocumentView::dropTile(std::map<int, std::unique_ptr<QOpenGLTexture>>::iterator tile)
{
    m_staleTiles.push_back(std::move(tile->second));
    m_tiles.erase(tile);
}

void DocumentView::dropTiles()
{
    while (!m_tiles.empty())
        dropTile(m_tiles.begin());
}

void DocumentView::releaseOpenGL()
{
    // textures go with their context current; all drawn again in the next one
    disconnect(m_contextGone);
    auto *surface = static_cast<QOpenGLWidget *>(viewport());
    surface->makeCurrent();
    m_tiles.clear();
    m_staleTiles.clear();
    m_blitter.reset();
    surface->doneCurrent();
    m_tilesWidth = 0;
}

DocumentView::~DocumentView()
{
    // (the viewport's context goes after this, with the viewport: not to be told then)
    if (m_glViewport)
        releaseOpenGL();
}

void DocumentView::pinch(double factor, const QPoint &center, bool done)
{
    const double before = zoomFactor();
    const double after = std::clamp(before * factor, minZoom, maxZoom);
    m_pinchFactor = 1;
    if (!done) {
        // only where OpenGL draws the page from its tiles; elsewhere the zoom waits for the end
        if (m_glViewport) {
            m_pinchFactor = after / before;
            m_pinchCenter = center;
            viewport()->update();
        }
        return;
    }
    if (after == before) {
        viewport()->update();
        return;
    }
    // the source line under the fingers stays there
    const double line = lineAt(verticalScrollBar()->value() + int(center.y() / before));
    setZoom(after);
    verticalScrollBar()->setValue(lineY(line) - int(center.y() / after));
}

void DocumentView::updateViewport(const QRect &rect)
{
    // the tiles under what changed drawn again
    if (m_glViewport) {
        if (rect.isNull()) {
            dropTiles();
        } else {
            const double top = verticalScrollBar()->value() * zoomFactor();
            const int first = int((rect.top() - 1 + top) / tileHeight);
            const int last = int((rect.bottom() + 1 + top) / tileHeight);
            for (auto it = m_tiles.lower_bound(first); it != m_tiles.end() && it->first <= last;)
                dropTile(it++);
        }
    }
    QLiteHtmlWidget::updateViewport(rect);
}

bool DocumentView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == verticalScrollBar() && event->type() == QEvent::Paint && m_barTimer.isActive()) {
        // drawn now; nothing more until the time is up
        watched->event(event);
        verticalScrollBar()->setUpdatesEnabled(false);
        return true;
    }
    return QLiteHtmlWidget::eventFilter(watched, event);
}

void DocumentView::setScrollIndicator()
{
    if (m_glViewport && !m_indicator)
        m_indicator = new ScrollIndicator(this, &m_keepIndicator);
}

void DocumentView::wheelEvent(QWheelEvent *event)
{
    // Ctrl with the wheel: larger or smaller, as in a browser, a step for each notch's worth
    if (event->modifiers() & Qt::ControlModifier) {
        m_wheelDelta += event->angleDelta().y();
        const int steps = m_wheelDelta / wheelStep;
        if (steps != 0) {
            m_wheelDelta -= steps * wheelStep;
            zoomBy(steps);
        }
        event->accept();
        return;
    }
    // Sideways (a touchpad, a tilting wheel, or Shift with the wheel): the code block under the
    // pointer scrolls, if it has more that way; else the page does
    int dx = event->angleDelta().x();
    if (dx == 0 && (event->modifiers() & Qt::ShiftModifier))
        dx = event->angleDelta().y();
    if (dx != 0 && scrollBoxAt(event->position().toPoint(), -dx * wheelPixels / wheelStep)) {
        event->accept();
        return;
    }
    QLiteHtmlWidget::wheelEvent(event);
}

void DocumentView::mousePressEvent(QMouseEvent *event)
{
    // on a code block's scrollbar: it is dragged, and nothing is selected
    if (event->button() == Qt::LeftButton) {
        m_draggedScrollbar = scrollbarAt(event->position().toPoint());
        if (m_draggedScrollbar >= 0) {
            m_dragX = event->position().toPoint().x();
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::LeftButton) {
        m_pressPos = event->position().toPoint();
        m_pressY = documentY(m_pressPos);
    }
    QLiteHtmlWidget::mousePressEvent(event);
}

void DocumentView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_draggedScrollbar >= 0) {
        const int x = event->position().toPoint().x();
        dragScrollbar(m_draggedScrollbar, x - m_dragX);
        m_dragX = x;
        event->accept();
        return;
    }
    QLiteHtmlWidget::mouseMoveEvent(event);
}

void DocumentView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_draggedScrollbar >= 0 && event->button() == Qt::LeftButton) {
        m_draggedScrollbar = -1;
        event->accept();
        return;
    }
    QLiteHtmlWidget::mouseReleaseEvent(event);
    if (event->button() != Qt::LeftButton)
        return;
    if (!selectedText().isEmpty())
        emit selectionMade();
    else if (m_hoveredLink.isEmpty()
             && (event->position().toPoint() - m_pressPos).manhattanLength() < QApplication::startDragDistance())
        emit clicked();
}

void DocumentView::mouseDoubleClickEvent(QMouseEvent *event)
{
    QLiteHtmlWidget::mouseDoubleClickEvent(event);
    if (event->button() == Qt::LeftButton && !selectedText().isEmpty())
        emit selectionMade();
}

void DocumentView::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Copy)) {
        copy();
        event->accept();
        return;
    }
    QLiteHtmlWidget::keyPressEvent(event);
}
