#include "markdownhighlighter.h"

#include <QPalette>

MarkdownHighlighter::MarkdownHighlighter(QTextDocument *parent)
    : QSyntaxHighlighter(parent)
    , m_fence(QStringLiteral("^\\s{0,3}(```|~~~)"))
{
    updateFormats(QPalette());
}

void MarkdownHighlighter::updateFormats(const QPalette &palette)
{
    const QColor text = palette.color(QPalette::Text);
    const QColor base = palette.color(QPalette::Base);
    const bool dark = base.lightness() < text.lightness();
    const QColor accent = palette.color(QPalette::Link);
    const QColor muted = QColor::fromRgbF((text.redF() + base.redF()) / 2, (text.greenF() + base.greenF()) / 2,
                                          (text.blueF() + base.blueF()) / 2);
    const QColor code = dark ? QColor(0xe6, 0x9f, 0x66) : QColor(0xa3, 0x4a, 0x00);

    m_heading = QTextCharFormat();
    m_heading.setFontWeight(QFont::Bold);
    m_heading.setForeground(accent);
    m_code = QTextCharFormat();
    m_code.setForeground(code);
    m_quote = QTextCharFormat();
    m_quote.setForeground(muted);
    m_quote.setFontItalic(true);
    m_frontMatter = QTextCharFormat();
    m_frontMatter.setForeground(muted);

    QTextCharFormat bold;
    bold.setFontWeight(QFont::Bold);
    QTextCharFormat italic;
    italic.setFontItalic(true);
    QTextCharFormat link;
    link.setForeground(accent);
    QTextCharFormat mark;
    mark.setForeground(accent);
    mark.setFontWeight(QFont::Bold);
    QTextCharFormat html;
    html.setForeground(muted);
    QTextCharFormat strike;
    strike.setFontStrikeOut(true);

    // in order: a later one is drawn over an earlier one
    m_rules = {
        {QRegularExpression(QStringLiteral("^\\s*([-*+]|\\d+[.)])\\s")), mark},
        {QRegularExpression(QStringLiteral("^\\s*[-*+]\\s\\[[ xX]\\]")), mark},
        {QRegularExpression(QStringLiteral("</?[A-Za-z][^>\\n]*>")), html},
        {QRegularExpression(QStringLiteral("(\\*|_)(?=\\S)(.+?)(?<=\\S)\\1")), italic},
        {QRegularExpression(QStringLiteral("(\\*\\*|__)(?=\\S)(.+?)(?<=\\S)\\1")), bold},
        {QRegularExpression(QStringLiteral("~~(?=\\S)(.+?)(?<=\\S)~~")), strike},
        {QRegularExpression(QStringLiteral("!?\\[[^\\]\\n]*\\]\\([^)\\n]*\\)")), link},
        {QRegularExpression(QStringLiteral("<(https?|mailto):[^>\\s]+>")), link},
        {QRegularExpression(QStringLiteral("`[^`\\n]+`")), m_code},
    };
    rehighlight();
}

void MarkdownHighlighter::highlightBlock(const QString &text)
{
    // fenced code: everything up to the closing fence
    const bool fence = m_fence.match(text).hasMatch();
    if (previousBlockState() == InFence) {
        setFormat(0, int(text.size()), m_code);
        setCurrentBlockState(fence ? Normal : InFence);
        return;
    }
    if (fence) {
        setFormat(0, int(text.size()), m_code);
        setCurrentBlockState(InFence);
        return;
    }
    setCurrentBlockState(Normal);

    // the front matter at the top
    if (currentBlock().blockNumber() == 0 && text == QStringLiteral("---")) {
        setFormat(0, int(text.size()), m_frontMatter);
        setCurrentBlockState(InFrontMatter);
        return;
    }
    if (previousBlockState() == InFrontMatter) {
        setFormat(0, int(text.size()), m_frontMatter);
        if (text != QStringLiteral("---") && text != QStringLiteral("..."))
            setCurrentBlockState(InFrontMatter);
        return;
    }

    if (text.startsWith(u'#')) {
        setFormat(0, int(text.size()), m_heading);
        return;
    }
    if (text.trimmed().startsWith(u'>')) {
        setFormat(0, int(text.size()), m_quote);
        return;
    }
    if (text.startsWith(QStringLiteral("    ")) || text.startsWith(u'\t')) {
        setFormat(0, int(text.size()), m_code);
        return;
    }
    for (const Rule &rule : std::as_const(m_rules)) {
        auto it = rule.pattern.globalMatch(text);
        while (it.hasNext()) {
            const auto match = it.next();
            setFormat(int(match.capturedStart()), int(match.capturedLength()), rule.format);
        }
    }
}
