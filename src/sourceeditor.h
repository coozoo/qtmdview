#pragma once

#include "textzoom.h"

#include <QPlainTextEdit>

class ScrollIndicator;

// The Markdown source, with line numbers beside it as in any editor: a number for each line of
// the file, on the first row of a long line that wraps; the cursor's line's number stands out
class SourceEditor : public QPlainTextEdit
{
    Q_OBJECT
public:
    explicit SourceEditor(QWidget *parent = nullptr);

    void setLineNumbersVisible(bool visible);
    bool lineNumbersVisible() const { return m_lineNumbers; }

    // for the column itself (a widget of its own over the editor's left margin)
    int lineNumberWidth() const;
    void paintLineNumbers(QPaintEvent *event);

    // a thin bar on the text while it scrolls, in place of the scroll bar (ScrollIndicator); only
    // where OpenGL draws the text
    void setScrollIndicator();

    // the text larger by `factor` (its font's size), within a readable range; back to the
    // system's size
    void zoomBy(double factor);
    void resetZoom();

    // The text and its line numbers drawn this many pixels higher, less than a line: the editor
    // scrolls by lines, a finger by pixels. Only where OpenGL draws them; 0 when it stops.
    void setPixelShift(int pixels);
    bool hasPixelShift() const { return m_gl; }

    // Places for the input method (Android's selection handles, its cursor) in the editor's own
    // coordinates, as it asks for them: QPlainTextEdit gives them in its viewport's, which the
    // line numbers' column puts further right (the handles were that far off the selection)
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    Q_INVOKABLE QVariant inputMethodQuery(Qt::InputMethodQuery query, QVariant argument) const;

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    // the selection in a colour its text reads well over (Appearance::readableHighlight)
    void updateSelectionColors();
    // the cursor's and the selection's places told to the input method again
    void updateInputMethodPlaces();
    // the whole viewport drawn, from its background up (an OpenGL viewport keeps nothing between
    // two drawings)
    void paintWhole();

    void updateMargin();
    void updateLineNumbers(const QRect &rect, int dy);

    QWidget *m_lineNumberArea = nullptr;
    // the text and its line numbers drawn by OpenGL, not into the window's image (GlSurface)
    bool m_gl = false;
    ScrollIndicator *m_indicator = nullptr;
    int m_shift = 0;
    TextZoom::WheelSteps m_wheelSteps;
    bool m_lineNumbers = true;
    int m_margin = -1;  // the column's width as laid out last
};
