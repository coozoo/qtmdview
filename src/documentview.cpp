#include "documentview.h"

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
#include <QOpenGLWidget>
#include <QPainter>
#include <QPalette>
#include <QScopedValueRollback>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <utility>

// The view's viewport when OpenGL draws it: each drawing is the view's whole page
class GlViewport : public QOpenGLWidget
{
public:
    explicit GlViewport(DocumentView *view)
        : QOpenGLWidget(view)
        , m_view(view)
    {
    }

protected:
    void paintGL() override { m_view->paintWhole(); }

private:
    DocumentView *m_view;
};

namespace {

const qint64 maxResourceSize = 64 * 1024 * 1024;
const int wheelStep = 120;  // QWheelEvent's angle for one notch
const int wheelPixels = 48;  // how far a code block scrolls sideways for one notch
const int indicatorHoldMs = 700;  // the scroll indicator shown after the page stops
const int indicatorFadeMs = 300;  // and then fading out
const int indicatorWidth = 4;
const int indicatorMargin = 2;  // from the page's edge
const int indicatorMinLength = 24;
const double indicatorAlpha = 0.45;  // of the text's colour
const int fadeFrameMs = 16;
// A scroll bar drawn with each step has the whole window's image copied each time (it is beside
// the OpenGL page): drawn this often at most, the page itself moving with every step
const int scrollBarFrameMs = 50;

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
    // Drawn by the GPU: a page drawn into the window's image went to the screen whole with every
    // step of a scroll (on Android copied and uploaded as a texture each time); OpenGL draws it
    // where it is shown. QTMDVIEW_RASTER=1 keeps the window's image, to compare.
    if (!qEnvironmentVariableIsSet("QTMDVIEW_RASTER")) {
        setViewport(new GlViewport(this));
        // the scroll area has its viewport fill its background, which on an OpenGL viewport is a
        // clear to the palette's window colour at every QPainter::begin(): litehtml's painter
        // wiped the page's own background, past the end of a short document (paintWhole fills it)
        viewport()->setAutoFillBackground(false);
        m_glViewport = true;
    }
    m_fadeTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_fadeTimer, &QTimer::timeout, this, [this] {
        // held while the page moves, then a drawing for each frame of the fading, and one when gone
        const qint64 elapsed = m_lastScroll.elapsed();
        if (elapsed < indicatorHoldMs) {
            m_fadeTimer.start(int(indicatorHoldMs - elapsed));
            return;
        }
        if (elapsed > indicatorHoldMs + indicatorFadeMs)
            m_fadeTimer.stop();
        else
            m_fadeTimer.setInterval(fadeFrameMs);
        viewport()->update();
    });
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
            else
                verticalScrollBar()->setAttribute(Qt::WA_UpdatesDisabled, false);
        });
        verticalScrollBar()->installEventFilter(this);
        connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
            if (verticalScrollBar()->isSliderDown())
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
    QAction *copyAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), tr("&Copy"), this,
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
    // an OpenGL viewport draws itself (GlViewport::paintGL), also when Qt does not ask for it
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
    {
        QPainter painter(viewport());
        painter.fillRect(all, viewport()->palette().color(QPalette::Base));
    }
    QPaintEvent whole(all);
    QLiteHtmlWidget::paintEvent(&whole);
    if (m_scrollIndicator) {
        QPainter painter(viewport());
        drawScrollIndicator(&painter);
    }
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

void DocumentView::setScrollIndicator(bool on)
{
    on = on && m_glViewport;
    if (on == m_scrollIndicator)
        return;
    m_scrollIndicator = on;
    setVerticalScrollBarPolicy(on ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    if (!on) {
        m_fadeTimer.stop();
        disconnect(m_scrolled);
        return;
    }
    m_scrolled = connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (m_keepIndicator)
            return;  // the page drawn again in the same place, not scrolled
        m_lastScroll.start();
        if (!m_fadeTimer.isActive())
            m_fadeTimer.start(indicatorHoldMs);
    });
}

double DocumentView::indicatorOpacity() const
{
    if (!m_lastScroll.isValid())
        return 0;
    const qint64 elapsed = m_lastScroll.elapsed();
    if (elapsed <= indicatorHoldMs)
        return 1;
    return std::max(0.0, 1.0 - double(elapsed - indicatorHoldMs) / indicatorFadeMs);
}

void DocumentView::drawScrollIndicator(QPainter *painter) const
{
    const QScrollBar *bar = verticalScrollBar();
    const double opacity = indicatorOpacity();
    if (opacity <= 0 || bar->maximum() <= bar->minimum())
        return;
    const QRect page = viewport()->rect();
    const double whole = double(bar->maximum() - bar->minimum() + bar->pageStep());
    const int length = std::max(indicatorMinLength, int(page.height() * bar->pageStep() / whole));
    const int top = int(double(page.height() - length) * (bar->value() - bar->minimum())
                        / (bar->maximum() - bar->minimum()));
    QColor color = palette().color(QPalette::Text);
    color.setAlphaF(indicatorAlpha * opacity);
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    const QRectF thumb(page.right() + 1 - indicatorMargin - indicatorWidth, top, indicatorWidth, length);
    painter->drawRoundedRect(thumb, indicatorWidth / 2.0, indicatorWidth / 2.0);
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
