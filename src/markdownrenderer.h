#pragma once

// QString before QByteArray: the other way round, GCC 16 warns of QChar inside Qt's headers
#include <QString>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QStringList>

// Markdown to HTML, with md4c as the parser. QtCore alone: the tests use it without a display.
//
// The HTML is our own rather than md4c-html's, for what a viewer needs and a converter does not:
//  * raw HTML in the text goes through a list of the tags HTML has. Anything else (<key>,
//    <filename>, List<String>) is shown as written, where a browser would drop it unseen
//  * headings get ids as GitHub makes them, letters of any script kept, so #links work
//  * task lists, GitHub's admonitions and footnotes come out as things litehtml can draw
//    (it has no form controls), and YAML front matter is shown apart instead of as a heading
class MarkdownRenderer
{
public:
    // What becomes of HTML written in the Markdown
    enum class RawHtml {
        KnownTags,  // tags HTML has pass, but for active ones; any other is shown as text (the default)
        All,        // everything passes, as CommonMark says (and Ghostwriter does)
        None        // all of it is shown as text
    };

    struct Options
    {
        RawHtml rawHtml = RawHtml::KnownTags;
        // tables, ~~strike~~, task lists, autolinks, footnotes, > [!NOTE]
        bool github = true;
        // a leading block between --- lines, as Jekyll, Hugo and Obsidian write it
        bool frontMatter = true;
    };

    // Where a block of the document starts in the source: the id of its element and its line,
    // from 0. A block that starts on the line of the one before has none (a list item and its
    // paragraph, the cells of a row): the first stands for them.
    struct SourceLine
    {
        QString id;
        int line = 0;
    };

    struct Heading
    {
        int level = 1;
        QString text;
        QString id;
        int line = -1;
    };

    // What a document has where, for finding things in the view and in the source
    struct Map
    {
        // in the order they are drawn, top to bottom
        QList<SourceLine> lines;
        QList<Heading> headings;
        // the text of each code block, as written, for its Copy link (qtmdview:copy/N)
        QStringList codeBlocks;
    };

    // The body of the document: what goes inside <body>. With `map` (the view), the blocks get
    // ids, code blocks a Copy link, each run of text a data-src attribute (where in the source,
    // in bytes, it starts), and `map` has the ids, the headings and the code
    static QByteArray toHtml(const QByteArray &markdown, const Options &options, Map *map = nullptr);
    static QByteArray toHtml(const QByteArray &markdown) { return toHtml(markdown, Options()); }

    // A whole page around a body, with the style sheet given
    static QByteArray page(const QByteArray &body, const QString &title, const QString &css);

    // The suffixes of Markdown files (and plain text, which is Markdown too): opened here when a
    // document links to one, listed first in the file dialogs
    static const QStringList &fileSuffixes();

    // The raw HTML of a document, as the mode lets it through
    static QByteArray filterRawHtml(const QByteArray &html, RawHtml mode);
    static bool isKnownTag(const QByteArray &name);
    // tags of HTML that run or fetch something (<script>, <iframe>, <base>...): with KnownTags
    // shown as written too
    static bool isActiveTag(const QByteArray &name);

    // GitHub's id for a heading: lower case, punctuation gone, spaces as '-'; the second one of a
    // text gets "-1", the third "-2". `used` remembers them for one document.
    static QString slug(const QString &text, QHash<QString, int> &used);
};
