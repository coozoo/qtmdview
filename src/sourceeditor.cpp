#include "sourceeditor.h"

#include "appearance.h"
#include "glsurface.h"
#include "scrollindicator.h"
#include "textzoom.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QFontDatabase>
#include <QPaintEvent>
#include <QInputMethod>
#include <QPainter>
#include <QScrollBar>
#include <QTextBlock>

#include <algorithm>
#include <cmath>

namespace {

const int numberPaddingLeft = 6;
const int numberPaddingRight = 8;
const int minDigits = 2;
const int tabSpaces = 4;  // a tab's width

class LineNumberArea : public QWidget
{
public:
    explicit LineNumberArea(SourceEditor *editor)
        : QWidget(editor)
        , m_editor(editor)
    {
        // it fills its whole background: scrolled, the numbers drawn are moved, and only the line
        // that comes into sight is drawn (a widget Qt cannot take for opaque is drawn whole)
        setAttribute(Qt::WA_OpaquePaintEvent);
    }

    QSize sizeHint() const override { return {m_editor->lineNumberWidth(), 0}; }

protected:
    void paintEvent(QPaintEvent *event) override { m_editor->paintLineNumbers(event); }

private:
    SourceEditor *m_editor;
};

QColor mix(const QColor &from, const QColor &to, double amount)
{
    return QColor::fromRgbF(from.redF() + (to.redF() - from.redF()) * amount,
                            from.greenF() + (to.greenF() - from.greenF()) * amount,
                            from.blueF() + (to.blueF() - from.blueF()) * amount);
}

} // namespace

SourceEditor::SourceEditor(QWidget *parent)
    : QPlainTextEdit(parent)
    , m_gl(GlSurface::enabled())
{
    if (m_gl) {
        // both moving with a scroll, both drawn by OpenGL: while only such widgets change, nothing
        // of the window's image is copied
        setViewport(new GlSurface([this] { paintWhole(); }));
        viewport()->setAutoFillBackground(false);
        // QPlainTextEdit lays text out for the viewport it was made with, which setViewport()
        // deleted: text laid out after that crashed
        document()->documentLayout()->setPaintDevice(viewport());
        m_lineNumberArea = new GlSurface(
            [this] {
                // with the line below, which comes into sight when shifted
                QPaintEvent whole(m_lineNumberArea->rect().adjusted(0, 0, 0, m_shift));
                paintLineNumbers(&whole);
            },
            this);
    } else {
        m_lineNumberArea = new LineNumberArea(this);
    }
    updateSelectionColors();
    // Scrolled, the cursor and the selection's ends are elsewhere on the screen: QPlainTextEdit
    // says so to the input method only when they move in the text, and Android's selection
    // handles stayed where they had been, over whatever is there now
    for (QScrollBar *bar : {verticalScrollBar(), horizontalScrollBar()})
        connect(bar, &QScrollBar::valueChanged, this, &SourceEditor::updateInputMethodPlaces);
    connect(this, &QPlainTextEdit::blockCountChanged, this, &SourceEditor::updateMargin);
    connect(this, &QPlainTextEdit::updateRequest, this, &SourceEditor::updateLineNumbers);
    // the cursor's line's number is drawn apart
    connect(this, &QPlainTextEdit::cursorPositionChanged, m_lineNumberArea, qOverload<>(&QWidget::update));
    updateMargin();
}

void SourceEditor::setLineNumbersVisible(bool visible)
{
    m_lineNumbers = visible;
    m_lineNumberArea->setVisible(visible);
    updateMargin();
}

int SourceEditor::lineNumberWidth() const
{
    if (!m_lineNumbers)
        return 0;
    const int digits = (std::max)(minDigits, int(QString::number((std::max)(1, blockCount())).size()));
    return numberPaddingLeft + fontMetrics().horizontalAdvance(u'9') * digits + numberPaddingRight;
}

void SourceEditor::updateMargin()
{
    // laid out again only for another width: doing it anyway, on every scroll, had the whole
    // editor and the window under it painted again for each line it moved
    const int width = lineNumberWidth();
    if (width != m_margin) {
        m_margin = width;
        setViewportMargins(width, 0, 0, 0);
    }
    const QRect area = contentsRect();
    const QRect column(area.left(), area.top(), width, area.height());
    if (m_lineNumberArea->geometry() != column)
        m_lineNumberArea->setGeometry(column);
}

void SourceEditor::updateLineNumbers(const QRect &rect, int dy)
{
    // scrolled: the numbers move with the text; else the part that changed is drawn again (by
    // OpenGL: all of it, each time)
    if (m_gl)
        m_lineNumberArea->update();
    else if (dy != 0)
        m_lineNumberArea->scroll(0, dy);
    else
        m_lineNumberArea->update(0, rect.y(), m_lineNumberArea->width(), rect.height());
    if (rect.contains(viewport()->rect()))
        updateMargin();
}

void SourceEditor::paintLineNumbers(QPaintEvent *event)
{
    QPainter painter(m_lineNumberArea);
    const QPalette pal = palette();
    const QColor base = pal.color(QPalette::Base);
    const QColor text = pal.color(QPalette::Text);
    painter.fillRect(event->rect(), mix(base, text, 0.04));
    painter.setFont(font());

    const int current = textCursor().blockNumber();
    const int width = m_lineNumberArea->width() - numberPaddingRight;
    const int rowHeight = fontMetrics().height();
    QTextBlock block = firstVisibleBlock();
    qreal top = blockBoundingGeometry(block).translated(contentOffset()).top();
    while (block.isValid() && top <= event->rect().bottom()) {
        const qreal bottom = top + blockBoundingRect(block).height();
        if (block.isVisible() && bottom >= event->rect().top()) {
            // on the block's first row: a wrapped line has one number
            painter.setPen(block.blockNumber() == current ? text : mix(base, text, 0.45));
            painter.drawText(QRectF(0, top, width, rowHeight), Qt::AlignRight | Qt::AlignVCenter,
                             QString::number(block.blockNumber() + 1));
        }
        block = block.next();
        top = bottom;
    }
}

void SourceEditor::zoomBy(double factor)
{
    TextZoom::zoomBy(this, factor);
}

void SourceEditor::resetZoom()
{
    QFont font = this->font();
    font.setPointSizeF(QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSizeF());
    setFont(font);
}

void SourceEditor::wheelEvent(QWheelEvent *event)
{
    // Ctrl with the wheel: larger or smaller, as the document
    if (event->modifiers() & Qt::ControlModifier) {
        if (const int steps = m_wheelSteps.add(event))
            zoomBy(std::pow(TextZoom::step, steps));
        event->accept();
        return;
    }
    QPlainTextEdit::wheelEvent(event);
}

QVariant SourceEditor::inputMethodQuery(Qt::InputMethodQuery query) const
{
    return inputMethodQuery(query, QVariant());
}

QVariant SourceEditor::inputMethodQuery(Qt::InputMethodQuery query, QVariant argument) const
{
    switch (query) {
    case Qt::ImEnabled:
    case Qt::ImHints:
    case Qt::ImInputItemClipRectangle:  // the editor's own, already
    case Qt::ImReadOnly:
        return QPlainTextEdit::inputMethodQuery(query, argument);
    default:
        break;
    }
    // the viewport's place in the editor, the text drawn shifted in it
    const QPoint offset = viewport()->pos() - QPoint(0, m_shift);
    switch (argument.userType()) {
    case QMetaType::QRectF:
        argument = argument.toRectF().translated(-offset);
        break;
    case QMetaType::QPointF:
        argument = argument.toPointF() - offset;
        break;
    case QMetaType::QRect:
        argument = argument.toRect().translated(-offset);
        break;
    case QMetaType::QPoint:
        argument = argument.toPoint() - offset;
        break;
    default:
        break;
    }
    const QVariant v = QPlainTextEdit::inputMethodQuery(query, argument);
    switch (v.userType()) {
    case QMetaType::QRectF:
        return v.toRectF().translated(offset);
    case QMetaType::QPointF:
        return v.toPointF() + offset;
    case QMetaType::QRect:
        return v.toRect().translated(offset);
    case QMetaType::QPoint:
        return v.toPoint() + offset;
    default:
        return v;
    }
}

void SourceEditor::updateInputMethodPlaces()
{
    if (hasFocus())
        QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle | Qt::ImAnchorRectangle
                                               | Qt::ImInputItemClipRectangle);
}

void SourceEditor::updateSelectionColors()
{
    // from the program's palette: this one's highlight is the mixed one already
    const QPalette colors = QApplication::palette(this);
    const QColor fill = Appearance::readableHighlight(colors);
    const QColor text = colors.color(QPalette::Text);
    QPalette own = palette();
    if (own.color(QPalette::Highlight) == fill && own.color(QPalette::HighlightedText) == text)
        return;  // (and no palette change of its own again)
    own.setColor(QPalette::Highlight, fill);
    own.setColor(QPalette::HighlightedText, text);
    setPalette(own);
}

void SourceEditor::setScrollIndicator()
{
    if (m_gl && !m_indicator)
        m_indicator = new ScrollIndicator(this);
}

bool SourceEditor::viewportEvent(QEvent *event)
{
    // an OpenGL viewport draws itself (paintWhole), also when Qt does not ask for it with a paint
    // event (after a resize)
    if (m_gl) {
        if (event->type() == QEvent::Paint)
            return false;
        // the editor lays out for the new size, and the viewport makes its surface that size: the
        // scroll area keeps a resize to itself, and the surface kept the size it was made with
        if (event->type() == QEvent::Resize) {
            QPlainTextEdit::viewportEvent(event);
            return false;
        }
    }
    return QPlainTextEdit::viewportEvent(event);
}

void SourceEditor::paintWhole()
{
    // shifted: with the line below, which comes into sight
    const QRect all = viewport()->rect().adjusted(0, 0, 0, m_shift);
    {
        QPainter painter(viewport());
        painter.fillRect(all, viewport()->palette().color(QPalette::Base));
    }
    QPaintEvent whole(all);
    QPlainTextEdit::paintEvent(&whole);
    if (m_indicator) {
        QPainter painter(viewport());
        painter.translate(0, m_shift);  // where it is, not with the text
        m_indicator->draw(&painter);
    }
}

void SourceEditor::setPixelShift(int pixels)
{
    if (!m_gl || pixels == m_shift)
        return;
    m_shift = pixels;
    for (QWidget *surface : {viewport(), m_lineNumberArea}) {
        static_cast<GlSurface *>(surface)->setShift(pixels);
        surface->update();
    }
    updateInputMethodPlaces();
}

void SourceEditor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    updateMargin();
}

void SourceEditor::changeEvent(QEvent *event)
{
    QPlainTextEdit::changeEvent(event);
    // a font of another width: the column too; other colours: the numbers' too
    if (event->type() == QEvent::FontChange) {
        updateMargin();
        setTabStopDistance(tabSpaces * fontMetrics().horizontalAdvance(u' '));
    }
    else if (event->type() == QEvent::PaletteChange) {
        updateSelectionColors();
        m_lineNumberArea->update();
    }
}
