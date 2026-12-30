#pragma once

#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>

// Colours for the Markdown source: headings, emphasis, code, links, quotes and list marks.
// By lines, as an editor needs it; the rendered view is what shows the document as it is.
class MarkdownHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
public:
    explicit MarkdownHighlighter(QTextDocument *parent);

    // the palette's colours, again after a change of theme
    void updateFormats(const QPalette &palette);

protected:
    void highlightBlock(const QString &text) override;

private:
    // QSyntaxHighlighter keeps a block's state as an int
    enum State : int { Normal = 0, InFence = 1, InFrontMatter = 2 };

    struct Rule
    {
        QRegularExpression pattern;
        QTextCharFormat format;
    };
    QList<Rule> m_rules;
    QTextCharFormat m_heading;
    QTextCharFormat m_code;
    QTextCharFormat m_quote;
    QTextCharFormat m_frontMatter;
    QRegularExpression m_fence;
};
