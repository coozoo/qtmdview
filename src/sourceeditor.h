#pragma once

#include <QPlainTextEdit>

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

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void updateMargin();
    void updateLineNumbers(const QRect &rect, int dy);

    QWidget *m_lineNumberArea = nullptr;
    bool m_lineNumbers = true;
    int m_margin = -1;  // the column's width as laid out last
};
