# Qt Markdown View

[![Release_Version](https://github.com/coozoo/qtmdview/actions/workflows/build_all.yml/badge.svg)](https://github.com/coozoo/qtmdview/actions/workflows/build_all.yml)
[![Tests](https://github.com/coozoo/qtmdview/actions/workflows/tests.yml/badge.svg)](https://github.com/coozoo/qtmdview/actions/workflows/tests.yml)
[![Copr build status](https://copr.fedorainfracloud.org/coprs/yura/qtmdview/package/qtmdview/status_image/last_build.png)](https://copr.fedorainfracloud.org/coprs/yura/qtmdview/package/qtmdview/)

**[Download page](https://coozoo.github.io/qtmdview/)**: the newest version for your system in one click.

## Pre-story

Today AI generates lot of complicated markdown files and often you need to read them. I've tried different readers and each of them has some problems, some not supported for long time. So I started my own with AI. 

A Markdown viewer that is an editor when asked. A file opens **rendered**, to be read;
<kbd>Ctrl</kbd>+<kbd>E</kbd> brings the source in beside it, with a live preview, and takes it away again.

![Qt Markdown View in Split: the contents, the source and the document beside it](images/screenshot.png)

* Three views: **Rendered** (<kbd>Ctrl</kbd>+<kbd>1</kbd>), **Split** (<kbd>Ctrl</kbd>+<kbd>2</kbd>), **Source** (<kbd>Ctrl</kbd>+<kbd>3</kbd>)
* Source and document scroll together by source line: the heading at the top of one is at the top of the other
* Click or select something in the document and the source beside it goes there (selecting the same
  text); <kbd>Ctrl</kbd>+<kbd>E</kbd> opens the source at the selection, or at what was being read
* GitHub's tables, task lists, strikethrough, autolinks, footnotes and `> [!NOTE]` admonitions
* Code blocks as GitHub has them: the language above, a Copy link, and long lines that scroll
  sideways in the block (Shift+wheel or a touchpad) instead of running out of it; on paper they wrap
* HTML written in the text that is not HTML (`<key>`, `List<String>`) is **shown as written**,
  not swallowed. *View → HTML in the Text* switches to strict CommonMark, or to no HTML at all
* Headings get GitHub's ids, in any script, so `[see](#Heading)` and links between files work
* YAML front matter is shown as a block of its own, not as a heading and a rule
* Reloads by itself when the file changes on disk, keeping the place
* Safe with documents from anywhere: pictures are read only from regular local files (no devices,
  no network paths); a link to anything but the web or another Markdown file opens only after
  asking; `<script>`, `<iframe>`, `<base>` and the like are shown as written, also in exported HTML
* Saves a file in its own encoding (UTF-8 or UTF-16, with or without a byte order mark), with
  Linux line endings unless *File → Line Endings* says Windows. A file that is not UTF-8 opens
  read-only rather than being saved with `�` in it
* A table of contents beside the document (<kbd>Ctrl</kbd>+<kbd>T</kbd>): a click takes the view and the source to the heading
* Export to HTML, and to PDF with the pictures, the headings as the PDF's bookmarks, page numbers,
  and pages that end between paragraphs, not through them (also `qtmdview --pdf out.pdf file.md`)
* Line numbers beside the source, as in any editor (*View → Line Numbers*)
* The document, the source and the contents each larger or smaller: <kbd>Ctrl</kbd> with the
  wheel, or *View → Zoom In / Out* for the one that has the focus; kept for the next time
* Find in the document or in the source; a status bar with the line, the column and the counts
* The system's colors, or light or dark ones, and any Qt style (*Edit → Preferences*);
  English and Ukrainian. A plain window with the system's title bar
* Tells when a newer release is out (*Help → Check for Updates*, and once a day unless switched
  off): the AppImage and the Windows installer update themselves, checked against GitHub's
  checksum; on Android the browser downloads the new APK, which Android installs over the old one;
  the zip and macOS get the release page. Packages from Copr and the PPA are updated by the system
* On Android, a phone's layout: the document or the source, one at a time, swiped from one to the
  other, or both in Split (one above the other, side by side when turned, the bar then at the
  side); the contents pulled down from the bar; a finger scrolls, a long press selects, two
  fingers zoom. Opens Markdown files from its Open button or a file manager (*Open with*) and
  saves them back
* With no file open, a big *Open a Markdown File* button in the middle of the page, and under it
  the files opened lately

Drawn by [litehtml](https://github.com/litehtml/litehtml), a small HTML/CSS engine: no web
browser inside, and the program is a few megabytes.

## Installation

Packages for Linux (AppImage, .deb), Windows (installer or zip), macOS and Android (an APK for
64-bit phones) are on the [releases page](https://github.com/coozoo/qtmdview/releases), and the
[download page](https://coozoo.github.io/qtmdview/) picks the one for your system.

Fedora, from [Copr](https://copr.fedorainfracloud.org/coprs/yura/qtmdview/):

```bash
sudo dnf copr enable yura/qtmdview
sudo dnf install qtmdview
```

Ubuntu, from the [PPA](https://launchpad.net/~coozoo/+archive/ubuntu/qtmdview):

```bash
sudo add-apt-repository ppa:coozoo/qtmdview
sudo apt install qtmdview
```

On macOS the downloaded app has to be allowed to run first:

```bash
# adjust the location to where the app is
xattr -dr com.apple.quarantine /Applications/qtmdview.app
codesign --force --deep --sign - /Applications/qtmdview.app
```

## Support Ukraine

🇺🇦 Ukraine is fighting for its independence against an empire: russia's full-scale invasion, begun
in 2022. If this program is useful to you, please consider helping Ukraine's defenders through
[Come Back Alive](https://savelife.in.ua/en/donate-en/#donate-army-card-once), one of the
largest and most trusted foundations supporting them.

The program links to this section rather than to a fund directly: a link inside a binary can
be swapped for a fake one by whoever repackages it, while this page is public and its history
can be checked.

## Building

Qt 6.2 or later (Widgets, and Linguist's `lrelease` for the translations).
Nothing else: the parser and the HTML engine are in `3rdparty/` and built in.

```sh
qmake6 && make -j$(nproc)
./qtmdview README.md
```

Tests: `qmake6 CONFIG+=tests && make check`.

Releases are built by GitHub Actions (`.github/workflows/build_all.yml`), as for
[qtjsondiff](https://github.com/coozoo/qtjsondiff) and
[trackrideviz](https://github.com/coozoo/trackrideviz): a push to `main` makes a release with an
AppImage and a .deb, a macOS .dmg and .zip, a Windows zip and installer, and an Android APK; other
branches keep them as workflow artifacts. `[skip ci]`, `[build linux]`, `[build win]`,
`[build mac]`, `[build android]` in the commit message choose what is built.

The phone's layout can be tried on the desktop: `./qtmdview --phone README.md` (the mouse stands
for the finger). On Android the document and the source are drawn by OpenGL; on a desktop into the
window's image unless *Edit → Preferences* says OpenGL (its driver costs some 100 MB).
`QTMDVIEW_OPENGL=1` draws as on the phone, `QTMDVIEW_RASTER=1` without OpenGL, whatever the
setting. `qtmdview.spec` builds an RPM from the `main` branch.

## Why another one

What the others got wrong, and how this one avoids it:

| Seen in | Problem | Here |
| --- | --- | --- |
| [CuteMarkEd](https://github.com/cloose/CuteMarkEd) | Built on QtWebKit, which Qt dropped; Dead since 2016 | Qt and nothing else; everything else is in the tree. CI builds all three systems on every push |
| Ghostwriter | no read-only view panels are not resizable | Unknown tags shown; the rendered view is the default |
| Okular | Tables drawn by QTextDocument, which knows little CSS | litehtml lays tables out as a browser does |
| Apostrophe and others | GTK with client-side decorations | Qt Widgets, the system's window frame |

### Parser: md4c, not md4qt

[md4qt](https://invent.kde.org/libraries/md4qt) (KDE, MIT) builds a tree with the source
position of every item, which would make jumping between source and view exact. It is about 15
times slower than cmark-gfm by its own benchmark (md4c is about as fast as cmark), its recent
bugs were in lists inside quotes, and it needs Qt 6 with CMake. [md4c](https://github.com/mity/md4c)
is one C file, CommonMark 0.31 with GitHub's extensions, and has been parsing for Qt itself
(`QTextDocument::setMarkdown`) for years. The renderer (`src/markdownrenderer.cpp`) is the only
code that knows the parser, so a change stays possible.

Source positions are still to be had from md4c: the text it hands over points into the source
buffer, so each block's first line is known. The view's blocks carry ids for them, which is how a
selection in the view is found in the source and how the two scroll together, line for line.

## To do

* Pictures from the web (fetched in the background, drawn when they arrive)
* Colors for code blocks by language
* Maths (`$...$`)

## Translations

`translations/*.ts`, built into the program. After changing texts in the code:
`lupdate -no-obsolete -locations none qtmdview.pro`, then translate the new ones in Qt Linguist.

## Contributing

Patches are welcome. A few rules of this project that are easy to miss.

### Send pull requests to `slave`, not `main`

`slave` is the integration branch: work is collected there and `main` only ever receives merges
from it. Every push to `main` builds a release, so nothing lands there untested. Branch off
`slave`:

```bash
git remote add upstream https://github.com/coozoo/qtmdview.git
git fetch upstream
git switch -c my-fix upstream/slave
```

If you already branched off `main`, rebase instead of only switching the base in the GitHub UI,
which would drag `main`'s merge commits into `slave`:

```bash
git rebase --onto upstream/slave upstream/main my-fix
git push --force-with-lease
```

Set the base to `slave` *before* you push. Changing the base afterwards fires a `pull_request`
event of type `edited`, which does not start the build; push once more to start it.

### Build tags

A push to `slave` or a pull request against it builds every platform, kept as workflow artifacts
rather than a release. Tags in the last commit message (or in the PR title or description) build
only some:

| Tag | Builds |
|---|---|
| `[build linux]` | Linux: the AppImage (the .deb is built too, but kept only in a release) |
| `[build win]` | Windows: the zip and the installer |
| `[build mac]` | the macOS .dmg (same as `[build mac dmg]`) |
| `[build mac zip]` | the macOS .zip |
| `[build android]` | the Android APK |
| `[skip ci]` | nothing |

### It has to build with Qt 6.2

The Linux packages are built on Ubuntu 22.04 with its own Qt 6.2, so that they run on every
system still in use and on all newer ones. Use nothing newer than Qt 6.2's API.

### `3rdparty/` changes go through its patches

md4c, litehtml, gumbo and qlitehtml are copies of their projects' sources. A change to them goes
into `3rdparty/patches/` as well, so that `tools/update-3rdparty.sh` keeps it when they are
updated; [3rdparty/README.md](3rdparty/README.md) says what each patch does.

### One concern per pull request

Please don't bundle build-configuration changes with a fix.

### Text and translations

Text in the program and the repository is in American English. New strings go through `tr()`;
update the `.ts` files with Qt 6's lupdate (see [Translations](#translations)). The Ukrainian
translation is kept complete: translate your strings, or say in the PR that you could not.

### Run the tests before submitting

The Tests workflow runs them on every push to `slave` and every pull request against it, but
please run them before you submit too (`qmake6 CONFIG+=tests && make check`), and say in the PR
on which platforms you tried the change.

### Keep the PR description in sync

GitHub does not rewrite a pull request's description when you force-push. If you drop or change
part of your work, edit the description too.

### If you are contributing from a fork

- The first pull request of a new contributor waits for a maintainer to approve its workflow
  run. This is normal.
- Pull requests from forks get no repository secrets, so steps that publish can fail for reasons
  that have nothing to do with your patch.

## License

GPL 3 (see `LICENSE`). Built in from `3rdparty/` (see `3rdparty/README.md`):
md4c (MIT), litehtml (BSD-3-Clause), gumbo (Apache 2.0), qlitehtml (GPL 3 with the Qt exception).

The icons that stand in where the desktop has none (Windows, macOS, Android) are from the Tango
Desktop Project, in the public domain ([text](images/icons/COPYING.Tango)); the zoom ones and
*Close* and *Export PDF* are put together from Tango's.
