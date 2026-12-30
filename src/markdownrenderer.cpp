#include "markdownrenderer.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>

#include <md4c.h>

#include <algorithm>

namespace {

const char replacementChar[] = "\xEF\xBF\xBD";  // U+FFFD, for the NUL characters of a text

void escape(QByteArray &out, const char *text, qsizetype size)
{
    qsizetype plain = 0;  // where the text not written yet starts
    for (qsizetype i = 0; i < size; ++i) {
        const char *entity = nullptr;
        switch (text[i]) {
        case '&': entity = "&amp;"; break;
        case '<': entity = "&lt;"; break;
        case '>': entity = "&gt;"; break;
        case '"': entity = "&quot;"; break;
        default: continue;
        }
        out.append(text + plain, i - plain);
        out.append(entity);
        plain = i + 1;
    }
    out.append(text + plain, size - plain);
}

void escape(QByteArray &out, const QByteArray &text)
{
    escape(out, text.constData(), text.size());
}

// An attribute of md4c (a link's target, an image's title): text with entities in it
void attribute(QByteArray &out, const MD_ATTRIBUTE &attr)
{
    for (int i = 0; attr.substr_offsets[i] < attr.size; ++i) {
        const MD_OFFSET offset = attr.substr_offsets[i];
        const MD_SIZE size = attr.substr_offsets[i + 1] - offset;
        switch (attr.substr_types[i]) {
        case MD_TEXT_NULLCHAR: out.append(replacementChar); break;
        case MD_TEXT_ENTITY: out.append(attr.text + offset, size); break;
        default: escape(out, attr.text + offset, size); break;
        }
    }
}

QByteArray attributeText(const MD_ATTRIBUTE &attr)
{
    return QByteArray(attr.text, attr.size);
}

struct Renderer
{
    const MarkdownRenderer::Options &options;
    QByteArray out;

    // Inside ![...](): the text is the image's alt, so no tags
    int imageNesting = 0;

    // The heading being written: its opening tag goes in at `headingStart` once its text, and
    // so its id, is known
    qsizetype headingStart = -1;
    unsigned headingLevel = 0;
    QByteArray headingText;
    QHash<QString, int> slugs;

    // The footnote being written, for the links back to where it is referred to
    QList<MD_BLOCK_FOOTNOTE_DEF_DETAIL> footnotes;

    // Where blocks start in the source, when asked for. md4c tells no positions, but its text
    // points into the source: a block's opening tag waits (`pending`, where the id would go) for
    // its first text, and so its line
    QList<MarkdownRenderer::SourceLine> *lines = nullptr;
    QList<MarkdownRenderer::Heading> *headings = nullptr;
    QStringList *codeBlocks = nullptr;
    // inside a code block: its text, as written, for the Copy link
    bool inCode = false;
    QByteArray codeText;
    const char *source = nullptr;
    qsizetype sourceSize = 0;
    qsizetype sourceOffset = 0;  // of `source` in the document, after the front matter
    QList<qsizetype> lineStarts;
    QList<qsizetype> pending;  // -1 for one whose line is known
    int headingLine = -1;
    int lastLine = -1;

    explicit Renderer(const MarkdownRenderer::Options &options) : options(options) {}

    // "<p", "<li": a block's tag, its id to come
    void openTag(const char *tag)
    {
        out.append(tag);
        if (lines)
            pending.append(out.size());
    }

    void closeTag()
    {
        if (lines)
            pending.removeLast();
    }

    void addLine(const QByteArray &id, int line)
    {
        lines->append({QString::fromUtf8(id), line});
        lastLine = line;
    }

    void placeText(const char *text)
    {
        if (text < source || text >= source + sourceSize)
            return;  // a line break of md4c's own, not of the source
        const qsizetype offset = sourceOffset + (text - source);
        const int line = int(std::upper_bound(lineStarts.cbegin(), lineStarts.cend(), offset) - lineStarts.cbegin()) - 1;
        if (headingStart >= 0 && headingLine < 0)
            headingLine = line;

        // the outermost block waiting has the line; those inside it start there too
        bool first = true;
        for (qsizetype &position : pending) {
            if (position < 0)
                continue;
            if (first && line != lastLine) {
                const QByteArray id = "md-line-" + QByteArray::number(line);
                const QByteArray attribute = " id=\"" + id + '"';
                out.insert(position, attribute);
                if (headingStart >= position)
                    headingStart += attribute.size();
                addLine(id, line);
            }
            first = false;
            position = -1;
        }
    }

    void cell(const char *tag, const MD_BLOCK_TD_DETAIL *detail)
    {
        openTag(tag);
        switch (detail->align) {
        case MD_ALIGN_LEFT: out.append(" style=\"text-align: left\""); break;
        case MD_ALIGN_CENTER: out.append(" style=\"text-align: center\""); break;
        case MD_ALIGN_RIGHT: out.append(" style=\"text-align: right\""); break;
        default: break;
        }
        out.append('>');
    }

    void enterBlock(MD_BLOCKTYPE type, void *detail)
    {
        switch (type) {
        case MD_BLOCK_DOC: break;
        case MD_BLOCK_QUOTE: out.append("<blockquote>\n"); break;
        case MD_BLOCK_UL: out.append("<ul>\n"); break;
        case MD_BLOCK_OL: {
            const unsigned start = static_cast<MD_BLOCK_OL_DETAIL *>(detail)->start;
            if (start == 1)
                out.append("<ol>\n");
            else
                out.append("<ol start=\"").append(QByteArray::number(start)).append("\">\n");
            break;
        }
        case MD_BLOCK_LI: {
            const auto *li = static_cast<MD_BLOCK_LI_DETAIL *>(detail);
            openTag("<li");
            if (!li->is_task) {
                out.append('>');
                break;
            }
            // litehtml draws no form controls: the box is a character
            const bool done = li->task_mark == 'x' || li->task_mark == 'X';
            out.append(done ? " class=\"task done\"><span class=\"task-box\">\xE2\x98\x91</span> "
                            : " class=\"task\"><span class=\"task-box\">\xE2\x98\x90</span> ");
            break;
        }
        case MD_BLOCK_HR: out.append("<hr>\n"); break;
        case MD_BLOCK_H:
            headingStart = out.size();
            headingLevel = static_cast<MD_BLOCK_H_DETAIL *>(detail)->level;
            headingText.clear();
            headingLine = -1;
            break;
        case MD_BLOCK_CODE: {
            // as GitHub has it: the language above the code and a Copy link; the code scrolls
            // sideways rather than wrapping (the view), and wraps on paper
            const auto *code = static_cast<MD_BLOCK_CODE_DETAIL *>(detail);
            const bool lang = code->lang.text != nullptr && code->lang.size > 0;
            openTag("<div");
            out.append(" class=\"code-block\">");
            if (lang || codeBlocks) {
                out.append("<div class=\"code-head\">");
                if (lang) {
                    out.append("<span class=\"code-lang\">");
                    attribute(out, code->lang);
                    out.append("</span>");
                }
                if (codeBlocks) {
                    out.append("<a class=\"code-copy\" href=\"qtmdview:copy/")
                        .append(QByteArray::number(codeBlocks->size())).append("\">");
                    escape(out, QCoreApplication::translate("MarkdownRenderer", "Copy").toUtf8());
                    out.append("</a>");
                }
                out.append("</div>");
            }
            out.append("<pre><code");
            if (lang) {
                out.append(" class=\"language-");
                attribute(out, code->lang);
                out.append('"');
            }
            out.append('>');
            inCode = true;
            codeText.clear();
            break;
        }
        case MD_BLOCK_HTML: break;
        case MD_BLOCK_P: openTag("<p"); out.append('>'); break;
        case MD_BLOCK_TABLE: out.append("<table>\n"); break;
        case MD_BLOCK_THEAD: out.append("<thead>\n"); break;
        case MD_BLOCK_TBODY: out.append("<tbody>\n"); break;
        case MD_BLOCK_TR: out.append("<tr>"); break;
        case MD_BLOCK_TH: cell("<th", static_cast<MD_BLOCK_TD_DETAIL *>(detail)); break;
        case MD_BLOCK_TD: cell("<td", static_cast<MD_BLOCK_TD_DETAIL *>(detail)); break;
        case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            out.append("<div class=\"footnotes\">\n<hr>\n<ol>\n");
            break;
        case MD_BLOCK_FOOTNOTE_DEF: {
            const auto *def = static_cast<MD_BLOCK_FOOTNOTE_DEF_DETAIL *>(detail);
            footnotes.append(*def);
            out.append("<li id=\"fn-").append(QByteArray::number(def->id)).append("\">");
            break;
        }
        case MD_BLOCK_ADMONITION: {
            // > [!NOTE] and the like, as GitHub shows them: a coloured bar and the kind as a title
            const QByteArray kind = attributeText(static_cast<MD_BLOCK_ADMONITION_DETAIL *>(detail)->type).toLower();
            out.append("<div class=\"admonition admonition-");
            escape(out, kind);
            out.append("\">\n<p class=\"admonition-title\">");
            escape(out, kind.left(1).toUpper() + kind.mid(1));
            out.append("</p>\n");
            break;
        }
        case MD_BLOCK_BLANK: break;
        }
    }

    void leaveBlock(MD_BLOCKTYPE type)
    {
        switch (type) {
        case MD_BLOCK_DOC: break;
        case MD_BLOCK_QUOTE: out.append("</blockquote>\n"); break;
        case MD_BLOCK_UL: out.append("</ul>\n"); break;
        case MD_BLOCK_OL: out.append("</ol>\n"); break;
        case MD_BLOCK_LI: out.append("</li>\n"); closeTag(); break;
        case MD_BLOCK_HR: break;
        case MD_BLOCK_H: {
            const QByteArray level = QByteArray::number(headingLevel);
            // not one of the ids made here for blocks and footnotes ("md-line-3", "fn-1")
            static const QRegularExpression generated(QStringLiteral("^(md-line-\\d+|fn-\\d+|fnref-\\d+-\\d+)$"));
            QString id = MarkdownRenderer::slug(QString::fromUtf8(headingText), slugs);
            while (generated.match(id).hasMatch())
                id = MarkdownRenderer::slug(QString::fromUtf8(headingText), slugs);
            QByteArray open = "<h" + level + " id=\"";
            escape(open, id.toUtf8());
            open.append("\">");
            out.insert(headingStart, open);
            out.append("</h").append(level).append(">\n");
            headingStart = -1;
            // its id is there already
            if (lines && headingLine >= 0 && headingLine != lastLine)
                addLine(id.toUtf8(), headingLine);
            if (headings)
                headings->append({int(headingLevel), QString::fromUtf8(headingText).simplified(), id, headingLine});
            break;
        }
        case MD_BLOCK_CODE:
            out.append("</code></pre></div>\n");
            closeTag();
            if (codeBlocks)
                codeBlocks->append(QString::fromUtf8(codeText));
            inCode = false;
            break;
        case MD_BLOCK_HTML: break;
        case MD_BLOCK_P: out.append("</p>\n"); closeTag(); break;
        case MD_BLOCK_TABLE: out.append("</table>\n"); break;
        case MD_BLOCK_THEAD: out.append("</thead>\n"); break;
        case MD_BLOCK_TBODY: out.append("</tbody>\n"); break;
        case MD_BLOCK_TR: out.append("</tr>\n"); break;
        case MD_BLOCK_TH: out.append("</th>"); closeTag(); break;
        case MD_BLOCK_TD: out.append("</td>"); closeTag(); break;
        case MD_BLOCK_FOOTNOTE_DEF_SECTION: out.append("</ol>\n</div>\n"); break;
        case MD_BLOCK_FOOTNOTE_DEF: {
            // a way back to each place the footnote is referred to
            const MD_BLOCK_FOOTNOTE_DEF_DETAIL def = footnotes.takeLast();
            const QByteArray id = QByteArray::number(def.id);
            for (unsigned ref = 1; ref <= def.ref_count; ++ref) {
                out.append(" <a class=\"footnote-back\" href=\"#fnref-").append(id).append('-')
                    .append(QByteArray::number(ref)).append("\">\xE2\x86\xA9</a>");
            }
            out.append("</li>\n");
            break;
        }
        case MD_BLOCK_ADMONITION: out.append("</div>\n"); break;
        case MD_BLOCK_BLANK: break;
        }
    }

    void enterSpan(MD_SPANTYPE type, void *detail)
    {
        if (imageNesting > 0) {
            // an image in the alt text of another: its alt text only
            if (type == MD_SPAN_IMG)
                ++imageNesting;
            return;
        }
        switch (type) {
        case MD_SPAN_EM: out.append("<em>"); break;
        case MD_SPAN_STRONG: out.append("<strong>"); break;
        case MD_SPAN_A: {
            const auto *a = static_cast<MD_SPAN_A_DETAIL *>(detail);
            out.append("<a href=\"");
            attribute(out, a->href);
            out.append('"');
            if (a->title.text != nullptr && a->title.size > 0) {
                out.append(" title=\"");
                attribute(out, a->title);
                out.append('"');
            }
            out.append('>');
            break;
        }
        case MD_SPAN_IMG:
            out.append("<img src=\"");
            attribute(out, static_cast<MD_SPAN_IMG_DETAIL *>(detail)->src);
            out.append("\" alt=\"");
            ++imageNesting;
            break;
        case MD_SPAN_CODE: out.append("<code>"); break;
        case MD_SPAN_INS: out.append("<ins>"); break;
        case MD_SPAN_DEL: out.append("<del>"); break;
        case MD_SPAN_LATEXMATH: out.append("<code class=\"math\">"); break;
        case MD_SPAN_LATEXMATH_DISPLAY: out.append("<code class=\"math display\">"); break;
        case MD_SPAN_WIKILINK:
            out.append("<a href=\"");
            attribute(out, static_cast<MD_SPAN_WIKILINK_DETAIL *>(detail)->target);
            out.append("\">");
            break;
        case MD_SPAN_U: out.append("<u>"); break;
        case MD_SPAN_SPOILER: out.append("<span class=\"spoiler\">"); break;
        case MD_SPAN_SUPERSCRIPT: out.append("<sup>"); break;
        case MD_SPAN_SUBSCRIPT: out.append("<sub>"); break;
        case MD_SPAN_FOOTNOTE_REF: {
            // whole in itself: no text follows
            const auto *ref = static_cast<MD_SPAN_FOOTNOTE_REF_DETAIL *>(detail);
            const QByteArray id = QByteArray::number(ref->id);
            out.append("<sup class=\"footnote-ref\"><a href=\"#fn-").append(id)
                .append("\" id=\"fnref-").append(id).append('-').append(QByteArray::number(ref->ref_id))
                .append("\">").append(id).append("</a></sup>");
            break;
        }
        case MD_SPAN_MARK: out.append("<mark>"); break;
        }
    }

    void leaveSpan(MD_SPANTYPE type, void *detail)
    {
        if (imageNesting > 0) {
            if (type != MD_SPAN_IMG || --imageNesting > 0)
                return;
            out.append('"');
            const auto *img = static_cast<MD_SPAN_IMG_DETAIL *>(detail);
            if (img->title.text != nullptr && img->title.size > 0) {
                out.append(" title=\"");
                attribute(out, img->title);
                out.append('"');
            }
            out.append('>');
            return;
        }
        switch (type) {
        case MD_SPAN_EM: out.append("</em>"); break;
        case MD_SPAN_STRONG: out.append("</strong>"); break;
        case MD_SPAN_A: out.append("</a>"); break;
        case MD_SPAN_IMG: break;
        case MD_SPAN_CODE: out.append("</code>"); break;
        case MD_SPAN_INS: out.append("</ins>"); break;
        case MD_SPAN_DEL: out.append("</del>"); break;
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY: out.append("</code>"); break;
        case MD_SPAN_WIKILINK: out.append("</a>"); break;
        case MD_SPAN_U: out.append("</u>"); break;
        case MD_SPAN_SPOILER: out.append("</span>"); break;
        case MD_SPAN_SUPERSCRIPT: out.append("</sup>"); break;
        case MD_SPAN_SUBSCRIPT: out.append("</sub>"); break;
        case MD_SPAN_FOOTNOTE_REF: break;
        case MD_SPAN_MARK: out.append("</mark>"); break;
        }
    }

    void text(MD_TEXTTYPE type, const char *text, MD_SIZE size)
    {
        if (inCode)
            codeText.append(type == MD_TEXT_NULLCHAR ? QByteArray(replacementChar) : QByteArray(text, size));
        if (lines && type != MD_TEXT_BR && type != MD_TEXT_SOFTBR && type != MD_TEXT_NULLCHAR)
            placeText(text);
        if (headingStart >= 0 && (type == MD_TEXT_NORMAL || type == MD_TEXT_CODE))
            headingText.append(text, size);
        // For the view: each run of text says where in the source it starts (in bytes), so that
        // what is selected there is found in the source exactly. A run is the text between two
        // marks or line breaks, never more than one line of the source. Not in an image's alt
        // text, which is an attribute.
        const bool anchored = lines && imageNesting == 0 && text >= source && text < source + sourceSize
            && (type == MD_TEXT_NORMAL || type == MD_TEXT_CODE || type == MD_TEXT_ENTITY
                || type == MD_TEXT_LATEXMATH);
        if (anchored)
            out.append("<span data-src=\"").append(QByteArray::number(sourceOffset + (text - source))).append("\">");
        switch (type) {
        case MD_TEXT_NULLCHAR: out.append(replacementChar); break;
        case MD_TEXT_BR: out.append(imageNesting > 0 ? " " : "<br>\n"); break;
        case MD_TEXT_SOFTBR: out.append(imageNesting > 0 ? " " : "\n"); break;
        // as written: md4c knows no list of entities, so &foo; is passed on for the HTML to show
        case MD_TEXT_ENTITY: out.append(text, size); break;
        case MD_TEXT_HTML:
            if (imageNesting > 0)
                escape(out, text, size);
            else
                out.append(MarkdownRenderer::filterRawHtml(QByteArray::fromRawData(text, size), options.rawHtml));
            break;
        default: escape(out, text, size); break;
        }
        if (anchored)
            out.append("</span>");
    }
};

int enterBlock(MD_BLOCKTYPE type, void *detail, void *renderer)
{
    static_cast<Renderer *>(renderer)->enterBlock(type, detail);
    return 0;
}

int leaveBlock(MD_BLOCKTYPE type, void *, void *renderer)
{
    static_cast<Renderer *>(renderer)->leaveBlock(type);
    return 0;
}

int enterSpan(MD_SPANTYPE type, void *detail, void *renderer)
{
    static_cast<Renderer *>(renderer)->enterSpan(type, detail);
    return 0;
}

int leaveSpan(MD_SPANTYPE type, void *detail, void *renderer)
{
    static_cast<Renderer *>(renderer)->leaveSpan(type, detail);
    return 0;
}

int text(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *renderer)
{
    static_cast<Renderer *>(renderer)->text(type, text, size);
    return 0;
}

// YAML front matter at the start of a document: a line "---", the YAML, and "---" or "..."
struct FrontMatter
{
    qsizetype yamlStart = 0;
    qsizetype yamlEnd = 0;
    qsizetype end = 0;  // where the Markdown starts; 0 when there is none
};

FrontMatter frontMatter(const QByteArray &markdown)
{
    FrontMatter found;
    qsizetype pos = 0;
    bool first = true;
    while (pos < markdown.size()) {
        qsizetype lineEnd = markdown.indexOf('\n', pos);
        const qsizetype next = lineEnd < 0 ? markdown.size() : lineEnd + 1;
        if (lineEnd < 0)
            lineEnd = markdown.size();
        QByteArray line = markdown.mid(pos, lineEnd - pos);
        if (line.endsWith('\r'))
            line.chop(1);
        if (first) {
            if (line != "---")
                return {};
            found.yamlStart = next;
            first = false;
        } else if (line == "---" || line == "...") {
            found.yamlEnd = pos;
            found.end = next;
            return found;
        }
        pos = next;
    }
    return {};
}

} // namespace

QByteArray MarkdownRenderer::toHtml(const QByteArray &markdown, const Options &options, Map *map)
{
    Renderer renderer(options);
    renderer.out.reserve(markdown.size() * 3 / 2 + 256);
    QList<SourceLine> *lines = map ? &map->lines : nullptr;
    if (map) {
        *map = Map();
        renderer.lines = lines;
        renderer.headings = &map->headings;
        renderer.codeBlocks = &map->codeBlocks;
        renderer.lineStarts.append(0);
        for (qsizetype i = markdown.indexOf('\n'); i >= 0; i = markdown.indexOf('\n', i + 1))
            renderer.lineStarts.append(i + 1);
    }

    QByteArray source = markdown;
    qsizetype sourceOffset = 0;
    if (options.frontMatter) {
        const FrontMatter yaml = frontMatter(markdown);
        if (yaml.end > 0) {
            renderer.out.append("<pre class=\"front-matter\"");
            if (lines) {
                renderer.out.append(" id=\"md-line-0\"");
                renderer.addLine("md-line-0", 0);
            }
            renderer.out.append("><code>");
            escape(renderer.out, markdown.constData() + yaml.yamlStart, yaml.yamlEnd - yaml.yamlStart);
            renderer.out.append("</code></pre>\n");
            source = markdown.mid(yaml.end);
            sourceOffset = yaml.end;
        }
    }
    renderer.source = source.constData();
    renderer.sourceSize = source.size();
    renderer.sourceOffset = sourceOffset;

    unsigned flags = 0;
    if (options.github)
        flags |= MD_DIALECT_GITHUB;
    if (options.rawHtml == RawHtml::None)
        flags |= MD_FLAG_NOHTML;

    MD_PARSER parser = {};
    parser.abi_version = 0;
    parser.flags = flags;
    parser.enter_block = enterBlock;
    parser.leave_block = leaveBlock;
    parser.enter_span = enterSpan;
    parser.leave_span = leaveSpan;
    parser.text = text;
    md_parse(source.constData(), MD_SIZE(source.size()), &parser, &renderer);
    return renderer.out;
}

QByteArray MarkdownRenderer::page(const QByteArray &body, const QString &title, const QString &css)
{
    QByteArray html;
    html.reserve(body.size() + css.size() + 256);
    html.append("<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n");
    // For a browser opening an exported page: no script of any kind runs (onerror=, javascript:
    // links, whatever raw HTML brought), and nothing but pictures is fetched from elsewhere.
    // litehtml, which draws the view, has no scripts and ignores it.
    html.append("<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; "
                "img-src * data:; media-src *; style-src 'unsafe-inline'; font-src data:\">\n<title>");
    escape(html, title.toUtf8());
    html.append("</title>\n<style>\n").append(css.toUtf8()).append("\n</style>\n</head>\n");
    html.append("<body>\n<div class=\"markdown-body\">\n").append(body).append("</div>\n</body>\n</html>\n");
    return html;
}

const QStringList &MarkdownRenderer::fileSuffixes()
{
    static const QStringList suffixes = {
        QStringLiteral("md"), QStringLiteral("markdown"), QStringLiteral("mdown"),
        QStringLiteral("mkd"), QStringLiteral("mkdn"), QStringLiteral("txt"),
    };
    return suffixes;
}

bool MarkdownRenderer::isKnownTag(const QByteArray &name)
{
    // HTML's elements, and SVG's outer one; the old ones a browser still knows too
    static const QSet<QByteArray> known = {
        "a", "abbr", "acronym", "address", "area", "article", "aside", "audio", "b", "base",
        "bdi", "bdo", "big", "blockquote", "body", "br", "button", "canvas", "caption", "center",
        "cite", "code", "col", "colgroup", "data", "datalist", "dd", "del", "details", "dfn",
        "dialog", "dir", "div", "dl", "dt", "em", "embed", "fieldset", "figcaption", "figure",
        "font", "footer", "form", "h1", "h2", "h3", "h4", "h5", "h6", "head", "header", "hgroup",
        "hr", "html", "i", "iframe", "img", "input", "ins", "kbd", "label", "legend", "li",
        "link", "main", "map", "mark", "menu", "meta", "meter", "nav", "nobr", "noscript",
        "object", "ol", "optgroup", "option", "output", "p", "param", "picture", "pre",
        "progress", "q", "rp", "rt", "ruby", "s", "samp", "script", "search", "section",
        "select", "small", "source", "span", "strike", "strong", "style", "sub", "summary",
        "sup", "svg", "table", "tbody", "td", "template", "textarea", "tfoot", "th", "thead",
        "time", "title", "tr", "track", "tt", "u", "ul", "var", "video", "wbr",
    };
    return known.contains(name.toLower());
}

bool MarkdownRenderer::isActiveTag(const QByteArray &name)
{
    // they do nothing in the view, which runs no scripts and loads nothing from the web, but they
    // would in a browser opening the exported page, or change where its links lead
    static const QSet<QByteArray> active = {
        "script", "iframe", "object", "embed", "base", "meta", "link", "frame", "frameset",
    };
    return active.contains(name.toLower());
}

QByteArray MarkdownRenderer::filterRawHtml(const QByteArray &html, RawHtml mode)
{
    if (mode == RawHtml::All)
        return html;
    QByteArray out;
    if (mode == RawHtml::None) {
        escape(out, html);
        return out;
    }

    out.reserve(html.size() + 16);
    const qsizetype size = html.size();
    qsizetype i = 0;
    while (i < size) {
        const char c = html.at(i);
        if (c != '<') {
            out.append(c);
            ++i;
            continue;
        }
        // a tag: <name or </name. Comments, <!DOCTYPE> and a lone '<' are left as they are
        qsizetype nameStart = i + 1;
        if (nameStart < size && html.at(nameStart) == '/')
            ++nameStart;
        qsizetype nameEnd = nameStart;
        while (nameEnd < size) {
            const char n = html.at(nameEnd);
            const bool letter = (n >= 'a' && n <= 'z') || (n >= 'A' && n <= 'Z');
            const bool digit = n >= '0' && n <= '9';
            if (!letter && !(nameEnd > nameStart && (digit || n == '-')))
                break;
            ++nameEnd;
        }
        const QByteArray name = html.mid(nameStart, nameEnd - nameStart);
        if (nameEnd > nameStart && (!isKnownTag(name) || isActiveTag(name)))
            out.append("&lt;");  // shown as written
        else
            out.append('<');
        ++i;
    }
    return out;
}

QString MarkdownRenderer::slug(const QString &text, QHash<QString, int> &used)
{
    QString base;
    base.reserve(text.size());
    for (const QChar c : text.trimmed().toLower()) {
        if (c.isLetterOrNumber() || c.isMark() || c == u'-' || c == u'_')
            base.append(c);
        else if (c.isSpace())
            base.append(u'-');
    }
    if (base.isEmpty())
        base = QStringLiteral("section");

    int &count = used[base];
    const QString id = count == 0 ? base : base + u'-' + QString::number(count);
    ++count;
    return id;
}
