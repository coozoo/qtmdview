#include "sourceeditor.h"

#include <QPaintEvent>
#include <QPainter>
#include <QTextBlock>

#include <algorithm>

namespace {

const int numberPaddingLeft = 6;
const int numberPaddingRight = 8;
const int minDigits = 2;

class LineNumberArea : public QWidget
{
public:
    explicit LineNumberArea(SourceEditor *editor)
        : QWidget(editor)
        , m_editor(editor)
    {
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
    , m_lineNumberArea(new LineNumberArea(this))
{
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
    setViewportMargins(lineNumberWidth(), 0, 0, 0);
    const QRect area = contentsRect();
    m_lineNumberArea->setGeometry(area.left(), area.top(), lineNumberWidth(), area.height());
}

void SourceEditor::updateLineNumbers(const QRect &rect, int dy)
{
    // scrolled: the numbers move with the text; else the part that changed is drawn again
    if (dy != 0)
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

void SourceEditor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    updateMargin();
}

void SourceEditor::changeEvent(QEvent *event)
{
    QPlainTextEdit::changeEvent(event);
    // a font of another width: the column too; other colours: the numbers' too
    if (event->type() == QEvent::FontChange)
        updateMargin();
    else if (event->type() == QEvent::PaletteChange)
        m_lineNumberArea->update();
}
