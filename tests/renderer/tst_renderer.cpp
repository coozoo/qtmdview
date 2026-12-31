#include "markdownrenderer.h"
#include "releasecheck.h"
#include "textfile.h"

#include <QRegularExpression>
#include <QTest>

// The Markdown to HTML step: what the view gets to draw
class TestRenderer : public QObject
{
    Q_OBJECT

private:
    static QByteArray html(const QByteArray &markdown,
                           MarkdownRenderer::RawHtml rawHtml = MarkdownRenderer::RawHtml::KnownTags)
    {
        MarkdownRenderer::Options options;
        options.rawHtml = rawHtml;
        return MarkdownRenderer::toHtml(markdown, options);
    }

private slots:
    // Ghostwriter's bug: an unknown tag in the text vanished
    void unknownTagsShown()
    {
        const QByteArray out = html("Press <key> to go, see List<String>.");
        QVERIFY2(out.contains("&lt;key>"), out);
        QVERIFY2(out.contains("List&lt;String>"), out);
    }

    void knownTagsPass()
    {
        const QByteArray out = html("Press <kbd>Ctrl</kbd> and <b>this</b>.");
        QVERIFY2(out.contains("<kbd>Ctrl</kbd>"), out);
        QVERIFY2(out.contains("<b>this</b>"), out);
    }

    void unknownTagInHtmlBlock()
    {
        const QByteArray out = html("<div>\n<key>\n</div>\n");
        QVERIFY2(out.contains("<div>"), out);
        QVERIFY2(out.contains("&lt;key>"), out);
    }

    void commentsKept()
    {
        const QByteArray out = html("a <!-- hidden --> b");
        QVERIFY2(out.contains("<!-- hidden -->"), out);
    }

    void rawHtmlModes()
    {
        QVERIFY(html("<key>x</key>", MarkdownRenderer::RawHtml::All).contains("<key>x</key>"));
        const QByteArray none = html("<b>x</b>", MarkdownRenderer::RawHtml::None);
        QVERIFY2(none.contains("&lt;b&gt;x&lt;/b&gt;"), none);
    }

    void codeIsEscaped()
    {
        const QByteArray out = html("`<key>` and\n\n```cpp\nif (a < b && c > d) {}\n```\n");
        QVERIFY2(out.contains("<code>&lt;key&gt;</code>"), out);
        QVERIFY2(out.contains("<pre><code class=\"language-cpp\">if (a &lt; b &amp;&amp; c &gt; d) {}"), out);
        // the language above it; no Copy link without the view's map
        QVERIFY2(out.contains("<span class=\"code-lang\">cpp</span>"), out);
        QVERIFY2(!out.contains("code-copy"), out);
    }

    // the view's Copy link copies the code as written, entities and all
    void codeBlockCopy()
    {
        MarkdownRenderer::Map map;
        const QByteArray out = MarkdownRenderer::toHtml("```sh\necho \"a < b\" &amp;\nls\n```\n\n```\nplain\n```\n",
                                                        MarkdownRenderer::Options(), &map);
        QCOMPARE(map.codeBlocks.size(), 2);
        QCOMPARE(map.codeBlocks.at(0), QStringLiteral("echo \"a < b\" &amp;\nls\n"));
        QCOMPARE(map.codeBlocks.at(1), QStringLiteral("plain\n"));
        QVERIFY2(out.contains("href=\"qtmdview:copy/0\""), out);
        QVERIFY2(out.contains("href=\"qtmdview:copy/1\""), out);
    }

    // every run of text in the view says where in the source it starts: the text found there is
    // the text in the run
    void sourceAnchors()
    {
        const QByteArray markdown = "# Head *ing*\n\nSome **bold** text, `code` and a [link](x.md)\n"
                                    "on two lines \\* with an escape.\n\n```\nblock\n```\n\n- an *item*\n";
        MarkdownRenderer::Map map;
        const QByteArray out = MarkdownRenderer::toHtml(markdown, MarkdownRenderer::Options(), &map);
        static const QRegularExpression span(QStringLiteral("<span data-src=\"(\\d+)\">([^<]*)</span>"));
        int count = 0;
        for (auto it = span.globalMatch(QString::fromUtf8(out)); it.hasNext(); ++count) {
            const QRegularExpressionMatch m = it.next();
            const QByteArray text = m.captured(2).toUtf8().replace("&amp;", "&").replace("&lt;", "<").replace("&gt;", ">");
            QCOMPARE(markdown.mid(m.captured(1).toInt(), text.size()), text);
        }
        QVERIFY2(count >= 12, out);
        // none without the view's map
        QVERIFY(!MarkdownRenderer::toHtml(markdown).contains("data-src"));
    }

    // a heading cannot take an id made for a block or a footnote
    void headingIdsNotGenerated()
    {
        MarkdownRenderer::Map map;
        MarkdownRenderer::toHtml("# md-line-0\n\n# fn-1\n", MarkdownRenderer::Options(), &map);
        QCOMPARE(map.headings.at(0).id, QStringLiteral("md-line-0-1"));
        QCOMPARE(map.headings.at(1).id, QStringLiteral("fn-1-1"));
    }

    void table()
    {
        const QByteArray out = html("| a | b | c |\n|:--|:-:|--:|\n| 1 | 2 | 3 |\n");
        QVERIFY2(out.contains("<table>"), out);
        QVERIFY2(out.contains("<th style=\"text-align: left\">a</th>"), out);
        QVERIFY2(out.contains("<td style=\"text-align: center\">2</td>"), out);
        QVERIFY2(out.contains("<td style=\"text-align: right\">3</td>"), out);
    }

    void headingIds()
    {
        const QByteArray out = html("# Hello, World!\n\n# Hello, World!\n\n## Заголовок `код`\n\n# ...\n");
        QVERIFY2(out.contains("<h1 id=\"hello-world\">"), out);
        QVERIFY2(out.contains("<h1 id=\"hello-world-1\">"), out);
        QVERIFY2(out.contains(QString::fromUtf8("<h2 id=\"заголовок-код\">").toUtf8()), out);
        QVERIFY2(out.contains("<h1 id=\"section\">"), out);
    }

    void taskList()
    {
        const QByteArray out = html("- [x] done\n- [ ] open\n");
        QVERIFY2(out.contains("<li class=\"task done\">"), out);
        QVERIFY2(out.contains("<li class=\"task\">"), out);
    }

    void admonition()
    {
        const QByteArray out = html("> [!WARNING]\n> Careful.\n");
        QVERIFY2(out.contains("<div class=\"admonition admonition-warning\">"), out);
        QVERIFY2(out.contains("<p class=\"admonition-title\">Warning</p>"), out);
    }

    void footnotes()
    {
        const QByteArray out = html("Text[^n].\n\n[^n]: The note.\n");
        QVERIFY2(out.contains("<a href=\"#fn-1\" id=\"fnref-1-1\">1</a>"), out);
        QVERIFY2(out.contains("<li id=\"fn-1\">"), out);
        QVERIFY2(out.contains("href=\"#fnref-1-1\""), out);
    }

    void frontMatter()
    {
        const QByteArray out = html("---\ntitle: x\n---\n# Heading\n");
        QVERIFY2(out.startsWith("<pre class=\"front-matter\"><code>title: x\n</code></pre>"), out);
        QVERIFY2(out.contains("<h1 id=\"heading\">Heading</h1>"), out);
        // a rule further down is a rule
        QVERIFY(!html("text\n\n---\n\nmore\n").contains("front-matter"));
        // an opening without an end is no front matter
        QVERIFY(!html("---\ntitle: x\n").contains("front-matter"));
    }

    void imageAltHasNoTags()
    {
        const QByteArray out = html("![a *b* <key>](pic.png \"T\")");
        QVERIFY2(out.contains("<img src=\"pic.png\" alt=\"a b &lt;key&gt;\" title=\"T\">"), out);
    }

    void linksAndEntities()
    {
        const QByteArray out = html("[x](a.md#part \"t&amp;\") &copy; &unknown;");
        QVERIFY2(out.contains("<a href=\"a.md#part\" title=\"t&amp;\">x</a>"), out);
        QVERIFY2(out.contains("&copy; &unknown;"), out);
    }

    void slug()
    {
        QHash<QString, int> used;
        QCOMPARE(MarkdownRenderer::slug(QStringLiteral("  What's New?  "), used), QStringLiteral("whats-new"));
        QCOMPARE(MarkdownRenderer::slug(QStringLiteral("snake_case and-dash"), used), QStringLiteral("snake_case-and-dash"));
        QCOMPARE(MarkdownRenderer::slug(QStringLiteral("What's new"), used), QStringLiteral("whats-new-1"));
    }

    // what is selected in the view is found in the source by these
    void sourceLines()
    {
        const QByteArray markdown = "---\ntitle: x\n---\n"   // 0-2
                                    "# Title\n"                // 3
                                    "\n"
                                    "Some *text*\nand more\n"   // 5-6
                                    "\n"
                                    "- item\n"                 // 8
                                    "- [x] done\n"             // 9
                                    "\n"
                                    "| a | b |\n|---|---|\n| c | d |\n"  // 11-13
                                    "\n"
                                    "```\ncode\n```\n"        // 15-17
                                    "\n"
                                    "## Заголовок\n";         // 19: an id in another script
        MarkdownRenderer::Map map;
        const QByteArray out = MarkdownRenderer::toHtml(markdown, MarkdownRenderer::Options(), &map);
        const QList<MarkdownRenderer::SourceLine> &lines = map.lines;
        QCOMPARE(map.headings.size(), 2);
        QCOMPARE(map.headings.first().text, QStringLiteral("Title"));
        QCOMPARE(map.headings.first().line, 3);
        QCOMPARE(map.headings.first().level, 1);
        QList<int> numbers;
        for (const auto &line : std::as_const(lines)) {
            numbers.append(line.line);
            QVERIFY2(out.contains("id=\"" + line.id.toUtf8() + '"'), qPrintable(line.id));
        }
        QCOMPARE(numbers, QList<int>({0, 3, 5, 8, 9, 11, 13, 16, 19}));
        QCOMPARE(lines.at(1).id, QStringLiteral("title"));  // a heading keeps its own id
        // as the view and the PDF look it up: the same text, not its UTF-8 bytes read as Latin-1
        QCOMPARE(lines.last().id, QString::fromUtf8("заголовок"));
        QCOMPARE(map.headings.last().id, lines.last().id);
        QVERIFY2(out.contains("<li id=\"md-line-9\" class=\"task done\">"), out);
        QVERIFY2(out.contains("<h1 id=\"title\"><span data-src=\"") && out.contains("\">Title</span></h1>"), out);
        // no ids unless asked
        QVERIFY(!MarkdownRenderer::toHtml(markdown).contains("md-line"));
    }

    // they would run in a browser opening the exported page
    void activeTagsShown()
    {
        const QByteArray out = html("<script>alert(1)</script> <iframe src=x></iframe> <b>bold</b>");
        QVERIFY2(out.contains("&lt;script>"), out);
        QVERIFY2(out.contains("&lt;iframe"), out);
        QVERIFY2(out.contains("<b>bold</b>"), out);
    }

    // saved, a file comes back as it was read
    void textFileRoundTrip()
    {
        const QByteArray crlf = "# T\r\nline\r\n";
        const TextFile::Decoded a = TextFile::decode(crlf);
        QVERIFY(a.valid);
        QVERIFY(a.format.crlf);
        QCOMPARE(a.text, QStringLiteral("# T\nline\n"));
        QCOMPARE(TextFile::encode(a.text, a.format), crlf);

        const QByteArray bom = "\xEF\xBB\xBF---\nx: 1\n---\n";
        const TextFile::Decoded b = TextFile::decode(bom);
        QVERIFY(b.format.bom);
        QVERIFY(b.text.startsWith(QStringLiteral("---")));  // front matter is seen, the mark is off
        QCOMPARE(TextFile::encode(b.text, b.format), bom);

        QByteArray utf16 = "\xFF\xFE";
        for (const char c : QByteArray("# Hi\n"))
            utf16.append(c).append('\0');
        const TextFile::Decoded c = TextFile::decode(utf16);
        QVERIFY(c.valid);
        QCOMPARE(c.text, QStringLiteral("# Hi\n"));
        QCOMPARE(TextFile::encode(c.text, c.format), utf16);
    }

    void textFileNotUtf8()
    {
        // CP1251 "Привіт": not UTF-8, so not to be saved over
        const TextFile::Decoded d = TextFile::decode("\xCF\xF0\xE8\xE2\xB3\xF2\n");
        QVERIFY(!d.valid);
        // UTF-16 with no byte order mark is valid UTF-8 byte by byte, but not text
        QVERIFY(!TextFile::decode(QByteArray("#\0 \0H\0i\0\n\0", 10)).valid);
        // a lone CR is a line end for md4c and for the editor alike
        QCOMPARE(TextFile::decode("a\rb").text, QStringLiteral("a\nb"));
    }

    void releaseTags()
    {
        // the version, then the minute it was built; a later version, or the same one built later
        const QString ours = QStringLiteral("0.01-202612311127_refs/heads/main");
        QVERIFY(ReleaseCheck::isNewer(QStringLiteral("0.02-202601010000_refs/heads/main"), ours));
        QVERIFY(ReleaseCheck::isNewer(QStringLiteral("0.01-202612311200_refs/heads/main"), ours));
        QVERIFY(!ReleaseCheck::isNewer(ours, ours));
        QVERIFY(!ReleaseCheck::isNewer(QStringLiteral("0.01-202612311000_refs/heads/main"), ours));
        // 0.10 is after 0.9, not before it as text
        QVERIFY(ReleaseCheck::isNewer(QStringLiteral("0.10-202601010000"), QStringLiteral("0.9-202612310000")));
        // what is no release's tag is never newer, nor is anything newer than it
        QVERIFY(!ReleaseCheck::isNewer(QStringLiteral("nightly"), ours));
        QVERIFY(!ReleaseCheck::isNewer(QStringLiteral("0.02-202601010000"), QString()));
    }

    void releaseAnswer()
    {
        // (plain literals: moc does not see the class past a raw string over several lines)
        const QByteArray json =
            "{\"tag_name\": \"0.02-202701011200_refs/heads/main\", \"name\": \"Release CI\","
            " \"body\": \"* new\", \"html_url\": \"https://github.com/coozoo/qtmdview/releases/tag/x\", \"draft\": false,"
            " \"assets\": ["
            "  {\"name\": \"Qt_Markdown_View-x86_64.AppImage\", \"size\": 10,"
            "   \"browser_download_url\": \"https://github.com/coozoo/qtmdview/releases/download/x/Qt_Markdown_View-x86_64.AppImage\","
            "   \"digest\": \"sha256:ABCDEF\"},"
            "  {\"name\": \"evil_WIN64_setup.exe\", \"size\": 5, \"browser_download_url\": \"http://example.com/evil_WIN64_setup.exe\"}"
            " ]}";
        const ReleaseCheck::Release release = ReleaseCheck::parse(json);
        QVERIFY(release.isValid());
        QCOMPARE(release.version, QStringLiteral("0.02"));
        QCOMPARE(release.built, QStringLiteral("202701011200"));
        QVERIFY(release.assetEndingWith(QStringLiteral("-x86_64.AppImage")));
        QCOMPARE(release.assetEndingWith(QStringLiteral("-x86_64.AppImage"))->sha256, QByteArray("abcdef"));
        // a file not over HTTPS is never one to download and run
        QVERIFY(!release.assetEndingWith(QStringLiteral("_WIN64_setup.exe")));
        // a draft, or an answer that is no release, is none
        QVERIFY(!ReleaseCheck::parse(QByteArray(json).replace("\"draft\": false", "\"draft\": true")).isValid());
        QVERIFY(!ReleaseCheck::parse("[]").isValid());
        QVERIFY(!ReleaseCheck::parse("not json").isValid());
    }

    void documentUri()
    {
        // what Android's picker and Open with give: no path, written in place
        QVERIFY(TextFile::isDocumentUri(QStringLiteral("content://com.android.externalstorage.documents/document/primary%3AREADME.md")));
        QVERIFY(!TextFile::isDocumentUri(QStringLiteral("/home/user/content:notes.md")));
        QVERIFY(!TextFile::isDocumentUri(QStringLiteral("README.md")));
    }

    void page()
    {
        const QByteArray out = MarkdownRenderer::page("<p>x</p>", QStringLiteral("a<b"), QStringLiteral("p{}"));
        QVERIFY2(out.contains("<title>a&lt;b</title>"), out);
        QVERIFY2(out.contains("<style>\np{}\n</style>"), out);
        QVERIFY2(out.contains("<div class=\"markdown-body\">\n<p>x</p>"), out);
        // an exported page runs no script in a browser, whatever the raw HTML has in it
        QVERIFY2(out.contains("Content-Security-Policy"), out);
        QVERIFY2(out.contains("default-src 'none'"), out);
    }
};

QTEST_APPLESS_MAIN(TestRenderer)
#include "tst_renderer.moc"
