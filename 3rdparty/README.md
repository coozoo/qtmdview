# Third-party code

Built into the program, so it needs nothing but Qt on any system, and draws the same everywhere.
`tools/update-3rdparty.sh` replaces these copies with newer ones.

| Folder | What | Version | License |
| --- | --- | --- | --- |
| `md4c/` | [md4c](https://github.com/mity/md4c), the Markdown parser (`md4c.c`, `md4c.h` only) | v0.6.0 | MIT (`md4c/LICENSE.md`) |
| `qlitehtml/` | [qlitehtml](https://code.qt.io/cgit/playground/qlitehtml.git), litehtml drawn by QPainter, from Qt Creator (`src/` only) | dcab056 (2026-11-25) | GPL-3.0-only WITH Qt-GPL-exception-1.0 (`qlitehtml/LICENSES`) |
| `litehtml/` | [litehtml](https://github.com/litehtml/litehtml) as Qt keeps it ([qttools-litehtml](https://code.qt.io/cgit/qt/qttools-litehtml.git)), with its copy of gumbo (`src/gumbo/`) | 9bc84b8 (2026-06-14) | BSD-3-Clause (`litehtml/LICENSE`); gumbo Apache-2.0 (`litehtml/src/gumbo/LICENSE`) |

litehtml is the commit qlitehtml's submodule names: the two change together.

Not taken: md4c's HTML renderer (our own is `src/markdownrenderer.cpp`), litehtml's other
containers, tests and docs, and qlitehtml's build files (`*.pri` here replace them).

Changed: only what `patches/` holds, which `tools/update-3rdparty.sh` applies again after an update.
Each is small and worth offering upstream:

* `qlitehtml.patch`
  * `anchorYs()` on `DocumentContainer` and `QLiteHtmlWidget`: where many elements start (the top
    of their border box), found in one walk through the document. `anchorY()` walks the whole
    document for each id, and the view and the PDF export want the place of every block; a PDF of
    a few hundred pages took minutes. The border box, so that a page break above a code block or a
    table row does not cut its padding.
  * `buildIndex()` (the text index for selection, made for every document) walks the tree once.
    It found each element among all its siblings, which is quadratic for a body of thousands of
    blocks.
  * `import_css()` imports each style sheet once per document, at most 64: a sheet that imports
    itself, or two that import each other, recursed until the program crashed.
  * Scrolling boxes (`overflow: auto`, as code blocks have it), which litehtml lays out and keeps
    the scroll position of: `set_clip()`/`del_clip()` were empty (a TODO), so their contents were
    drawn outside them; `scrollBoxAt()` scrolls the one at a place sideways (litehtml's
    `document::on_scroll()`); a thin scrollbar is drawn in its bottom padding (not on paper), and
    can be dragged (`scrollbarAt()`, `dragScrollbar()`).
  * Selecting: a press that hits no word (between two lines, past a line's end) starts at the
    nearest word of the block, rather than selecting the whole paragraph or code block; the hit
    test also goes into inline elements over several lines, whose placement is their first line.
    Whitespace litehtml collapsed (a source line break and the spaces after it) gets no mark: its
    box was its paragraph's corner.
  * `layoutGeneration()`: how many times the document has been laid out, so that places measured
    in it (the view's block heights) are measured again after any new layout, whatever caused it.
  * `selectionAnchor()`: where the selection starts or ends, as an attribute of the nearest
    element around it (the view's runs of text carry their place in the source, `data-src`) and
    the characters from that element's start; the source then selects exactly what the view did.
  * `scrollContentsBy()` moves the pixels already drawn and has only what comes into sight drawn
    (at zoom 1: the scroll bars count the page's unzoomed pixels). QAbstractScrollArea's own drew
    the whole page again for every step of a scroll: on a phone, most of a core while a finger
    moved it.
  * Every change to the page goes through the virtual `updateViewport()`, and `drawPage()` draws
    a strip of it into any painter: the view keeps the page drawn in tiles, and draws again only
    those a change touches. A find that scrolls to its match also has the selection drawn again.
  * The selection is filled with the highlight colour mixed into the page's background, as much of
    it as leaves the text 7:1 contrast (WCAG's stricter level): the text keeps its own colour over
    it, and a light highlight under a dark theme's light text (Android's) left it hard to read.
  * Text is laid out once per run of text and font (`QStaticText`, kept by `DocumentContainer`
    until the document or its fonts go): `QPainter::drawText()` itemized and shaped every run
    again each time it was drawn.
* `litehtml.patch`
  * Drawing skips blocks of the flow that lie wholly outside the part being drawn. litehtml walked
    the whole document for every repaint and every printed page; a PDF export was pages ×
    elements.
  * `render_item::get_scroll_view()`, for drawing a box's scrollbar.

Anything else goes upstream, or into a `*.pri` here, not into these files.
