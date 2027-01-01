#include "mainwindow.h"

#include "contentspanel.h"
#include "contentsview.h"
#include "documentview.h"
#include "markdownhighlighter.h"
#include "pdfexport.h"
#include "phonedialog.h"
#include "preferencesdialog.h"
#include "sourceeditor.h"
#include "textzoom.h"
#include "touchgestures.h"
#include "updater.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QScroller>
#include <QScrollBar>
#include <QSettings>
#include <QSplitter>
#include <QStatusBar>
#include <QStyleHints>
#include <QTextBlock>
#include <QTextBrowser>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace {

const int maxRecentFiles = 10;
const int editPauseMs = 250;     // after the last key, before the view and the counts follow
const int messageMs = 3000;      // how long a message stays in the status bar
const int findMessageMs = 4000;
const int longMessageMs = 8000;
const int diskSettleMs = 100;    // after a change on disk, before the file is read
const QSize defaultWindowSize(1100, 800);
const QSize phoneWindowSize(400, 820);  // the phone's layout tried on the desktop
const int barPullDistances = 3;  // a pull from the phone's bar this many drag distances long
const int updateCheckDelayMs = 8000;  // after the start, the window first
const int updateCheckHours = 20;      // once a day, give or take
const QSize releaseNotesSize(560, 440);
const double openButtonScale = 1.4;  // the empty page's Open button, larger than the others
const int recentShown = 6;  // files opened lately, under it
const int startPageWidth = 520;  // at most
const int startPageMargin = 16;  // from the page's sides
const int startPageSpacing = 16;  // between Open and the files
const int phoneSplitterHandle = 14;  // the line between the source and the document, on a phone
const char dailyCheckKey[] = "update/daily";
const char lastCheckKey[] = "update/lastCheck";
const char skippedReleaseKey[] = "update/skipped";
#ifdef Q_OS_ANDROID
bool phoneAsked = true;
#else
bool phoneAsked = false;
#endif
const char repositoryUrl[] = "https://github.com/coozoo/qtmdview";
const char issuesUrl[] = "https://github.com/coozoo/qtmdview/issues";
// the README's section, not a fund itself: a link in a binary can be swapped by whoever
// repackages it, the page's history can be checked
const char supportUkraineUrl[] = "https://github.com/coozoo/qtmdview#support-ukraine";
// the marked line of the cursor in the source, over the base colour
const int lineHighlightAlphaDark = 70;
const int lineHighlightAlphaLight = 40;

// A menu item with a shortcut. QMenu's own overloads for it changed order in Qt 6.3, and
// Ubuntu 22.04 has 6.2.
template<typename Receiver, typename Slot>
QAction *menuAction(QMenu *menu, const QIcon &icon, const QString &text, const QKeySequence &shortcut,
                    const Receiver *receiver, Slot slot)
{
    QAction *action = menu->addAction(icon, text);
    action->setShortcut(shortcut);
    QObject::connect(action, &QAction::triggered, receiver, slot);
    return action;
}

template<typename Receiver, typename Slot>
QAction *menuAction(QMenu *menu, const QString &text, const QKeySequence &shortcut, const Receiver *receiver,
                    Slot slot)
{
    return menuAction(menu, QIcon(), text, shortcut, receiver, slot);
}

// a setting that holds an enumerator, or the default when it holds anything else
template<typename Enum>
Enum enumSetting(const QSettings &settings, const QString &key, Enum fallback, Enum last)
{
    bool ok = false;
    const int value = settings.value(key).toInt(&ok);
    return ok && value >= 0 && value <= int(last) ? Enum(value) : fallback;
}

// A file's name to show. An Android document's is the name Android gives it where Qt has one,
// else the end of its address (a document id, often the name)
QString displayName(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    // Android's own name as it is ("Notes 10:30.md"); only an address's end is a document id to
    // be read (primary%3ADocuments%2Fnotes.md), whose last part is the name
    if (!TextFile::isDocumentUri(path) || name != path.section(u'/', -1))
        return name;
    const QString decoded = QUrl::fromPercentEncoding(name.toUtf8());
    return decoded.mid((std::max)(decoded.lastIndexOf(u'/'), decoded.lastIndexOf(u':')) + 1);
}

// a file as it is named in messages: its path, or an Android document's name
QString nativePath(const QString &path)
{
    return TextFile::isDocumentUri(path) ? displayName(path) : QDir::toNativeSeparators(path);
}

// what a file is known by in this window: its canonical path, or an Android document's address
QString canonicalPath(const QString &path)
{
    return TextFile::isDocumentUri(path) ? path : QFileInfo(path).canonicalFilePath();
}

enum class BarIcon { Contents, Open, Find, More };

// The phone bar's pictures, drawn: an icon theme is a Linux desktop's, and Android has none
QIcon barIcon(BarIcon kind, const QColor &color)
{
    const int size = 24;
    const qreal ratio = 4;
    QPixmap pixmap(QSize(size, size) * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 2, Qt::SolidLine, Qt::RoundCap));
    switch (kind) {
    case BarIcon::Contents:
        for (const int y : {7, 12, 17})
            painter.drawLine(QPointF(5, y), QPointF(19, y));
        break;
    case BarIcon::Open: {
        painter.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath folder;
        folder.moveTo(3.5, 18.5);
        folder.lineTo(3.5, 6.5);
        folder.lineTo(9, 6.5);
        folder.lineTo(11, 8.5);
        folder.lineTo(20.5, 8.5);
        folder.lineTo(20.5, 18.5);
        folder.closeSubpath();
        painter.drawPath(folder);
        break;
    }
    case BarIcon::Find:
        painter.drawEllipse(QPointF(10.5, 10.5), 5.5, 5.5);
        painter.drawLine(QPointF(14.5, 14.5), QPointF(19.5, 19.5));
        break;
    case BarIcon::More:
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        for (const int y : {6, 12, 18})
            painter.drawEllipse(QPointF(12, y), 2, 2);
        break;
    }
    return QIcon(pixmap);
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setAcceptDrops(true);

    m_editor = new SourceEditor(this);
    m_editor->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));  // (its tabs follow it)
    m_editor->setAcceptDrops(false);  // files dropped open, rather than going in as text
    m_highlighter = new MarkdownHighlighter(m_editor->document());

    m_view = new DocumentView(this);
    m_phone = phoneLayout();

    // a finger's gestures, on a phone: the page scrolls by pixels, the source by lines
    m_viewGestures = new TouchGestures(
        m_view,
        [this](int dy) {
            QScrollBar *bar = m_view->verticalScrollBar();
            const int before = bar->value();
            bar->setValue(before + dy);
            return bar->value() != before;
        },
        [this](const QPoint &pos, int dx) { return m_view->scrollBoxAt(pos, dx); });
    m_editorGestures = new TouchGestures(m_editor, [this](int dy) {
        // whole lines scrolled, the rest of a line shown as a shift of the drawn text
        const int lineHeight = m_editor->fontMetrics().lineSpacing();
        QScrollBar *bar = m_editor->verticalScrollBar();
        const int before = bar->value();
        m_editorPan += double(dy) / lineHeight;
        const int lines = int(std::floor(m_editorPan));
        // the fraction first: the page follows the scroll bar's change with it (both counted, it
        // went a line too far, and came back the next frame)
        m_editorPan -= lines;
        const bool atEnd = before + lines < bar->minimum() || before + lines >= bar->maximum();
        if (atEnd)
            m_editorPan = 0;  // no further
        m_editor->setPixelShift(int(std::lround(m_editorPan * lineHeight)));
        if (lines != 0)
            bar->setValue(before + lines);
        if (bar->value() == before)
            syncViewToEditor();  // (else the scroll bar's change did)
        return bar->value() != before || m_editorPan != 0;
    });
    // stopped: on a whole line, so that a tap goes where it is seen
    connect(m_editorGestures, &TouchGestures::settled, this, [this] {
        // (not shown as a shift, drawn without OpenGL: kept for the next drag, as a part of a line)
        if (!m_editor->hasPixelShift())
            return;
        const bool next = m_editorPan >= 0.5;
        m_editorPan = 0;
        m_editor->setPixelShift(0);
        QScrollBar *bar = m_editor->verticalScrollBar();
        const int before = bar->value();
        if (next)
            bar->setValue(before + 1);
        if (bar->value() == before)
            syncViewToEditor();
    });
    // two fingers: the page follows them as they move; the source, with its lines laid out
    // again, once they are lifted
    m_viewGestures->setPinch(
        [this](double factor, const QPoint &center, bool done) { m_view->pinch(factor, center, done); });
    m_editorGestures->setPinch([this](double factor, const QPoint &, bool done) {
        if (!done)
            return;
        m_editorPan = 0;  // a part of a line of the old size
        m_editor->setPixelShift(0);
        m_editor->zoomBy(factor);
    });
    for (TouchGestures *gestures : {m_viewGestures, m_editorGestures}) {
        connect(gestures, &TouchGestures::swiped, this,
                [this](bool towardsLeft) {
                    if (m_mode != Mode::Split)  // both are shown already
                        showOnPhone(towardsLeft ? Mode::Source : Mode::Rendered);
                });
    }

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->addWidget(m_editor);
    m_splitter->addWidget(m_view);
    m_splitter->setChildrenCollapsible(false);

    createFindBar();
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_splitter, 1);
    layout->addWidget(m_findBar);
    setCentralWidget(central);

    // one pause in typing, one copy of the text, for the view and the counts both
    m_editTimer.setSingleShot(true);
    m_editTimer.setInterval(editPauseMs);
    connect(&m_editTimer, &QTimer::timeout, this, &MainWindow::editPaused);
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this] {
        m_viewStale = true;
        m_editTimer.start();
        updateOpenButton();  // gone with the first letter of a new document
    });
    connect(m_editor->document(), &QTextDocument::modificationChanged, this, &QMainWindow::setWindowModified);
    // one way only, the view after the source: two following each other jump
    connect(m_editor->verticalScrollBar(), &QScrollBar::valueChanged, this, &MainWindow::syncViewToEditor);

    // what is selected in the view is found in the source beside it
    // (with the source hidden, nothing: it is gone to with Ctrl+E or Go to Source)
    connect(m_view, &DocumentView::selectionMade, this, [this] {
        if (m_mode == Mode::Split)
            showViewInSource(ViewPlace::Pressed);
    });
    connect(m_view, &DocumentView::clicked, this, [this] {
        if (m_mode == Mode::Split)
            showViewInSource(ViewPlace::Pressed);
    });
    connect(m_view, &DocumentView::sourceRequested, this, [this] {
        goToSource(ViewPlace::Pressed);
        m_editor->setFocus();
    });
    connect(m_view, &DocumentView::codeCopied, this, [this] { statusBar()->showMessage(tr("Copied"), messageMs); });
    connect(m_view, &DocumentView::openRequested, this, [this](const QString &path, const QString &fragment) {
        if (maybeSave())
            openFile(path, fragment);
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &MainWindow::fileChangedOnDisk);
    // a file deleted and made again (a git checkout, a slow editor) is no longer watched; its
    // folder tells when it is back
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (!m_path.isEmpty() && !m_watcher.files().contains(m_path) && QFileInfo::exists(m_path))
            fileChangedOnDisk(m_path);
    });

    // the headings, beside the document (View > Contents)
    m_contents = new ContentsView(this);
    m_contentsDock = new QDockWidget(tr("Contents"), this);
    m_contentsDock->setObjectName(QStringLiteral("contentsDock"));
    m_contentsDock->setWidget(m_contents);
    m_contentsDock->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable);
    addDockWidget(Qt::LeftDockWidgetArea, m_contentsDock);
    m_contentsDock->hide();
    connect(m_contents, &ContentsView::headingActivated, this, &MainWindow::goToHeading);
    connect(m_contentsDock, &QDockWidget::visibilityChanged, this, &MainWindow::updateContentsPosition);
    connect(m_view, &DocumentView::rendered, this, [this] {
        m_contents->setHeadings(m_view->map().headings);
        updateContentsPosition();
    });
    // in Split the view follows the source: its own scrolling says it all
    connect(m_view->verticalScrollBar(), &QScrollBar::valueChanged, this, &MainWindow::updateContentsPosition);
    connect(m_editor->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (m_mode == Mode::Source)
            updateContentsPosition();
    });

    // always there, as in an editor: where the cursor is, how long the text is
    m_positionLabel = new QLabel(this);
    m_countLabel = new QLabel(this);
    m_positionLabel->setContentsMargins(6, 0, 12, 0);
    m_countLabel->setContentsMargins(6, 0, 6, 0);
    statusBar()->addPermanentWidget(m_positionLabel);
    statusBar()->addPermanentWidget(m_countLabel);

    // a newer release: a link in the status bar and an item in Help, nothing that pops up
    m_releaseCheck = new ReleaseCheck(this);
    connect(m_releaseCheck, &ReleaseCheck::newer, this, [this](const ReleaseCheck::Release &release) {
        m_newRelease = release;
        const bool skipped = release.tag == QSettings().value(QString::fromLatin1(skippedReleaseKey)).toString();
        if (!skipped || m_updateAsked) {
            const QString text = tr("Version %1 is available").arg(release.version);
            m_updateLabel->setText(QStringLiteral("<a href=\"#\">%1</a>").arg(text.toHtmlEscaped()));
            m_updateLabel->setVisible(!m_phone);
            m_updateAction->setText(tr("Update to Version %1...").arg(release.version));
            m_updateAction->setVisible(true);
            if (m_phone && !m_updateAsked)  // no status bar to keep a link in
                statusBar()->showMessage(text, longMessageMs);
        }
        if (m_updateAsked)
            showNewRelease();
    });
    connect(m_releaseCheck, &ReleaseCheck::upToDate, this, [this] {
        if (m_updateAsked)
            QMessageBox::information(this, tr("Check for Updates"),
                                     tr("This is the latest version, %1.").arg(QApplication::applicationVersion()));
    });
    connect(m_releaseCheck, &ReleaseCheck::failed, this, [this](const QString &why) {
        if (m_updateAsked)
            showError(tr("Check for Updates"), tr("Could not find out about newer versions: %1").arg(why));
    });
    m_updateLabel = new QLabel(this);
    m_updateLabel->setTextFormat(Qt::RichText);
    m_updateLabel->setToolTip(tr("What is new, and how to get it"));
    m_updateLabel->setContentsMargins(6, 0, 6, 0);
    m_updateLabel->hide();
    connect(m_updateLabel, &QLabel::linkActivated, this, &MainWindow::showNewRelease);
    statusBar()->addPermanentWidget(m_updateLabel);
    connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, &MainWindow::highlightCurrentLine);
    connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, &MainWindow::updatePosition);
    connect(m_editor, &QPlainTextEdit::selectionChanged, this, &MainWindow::updatePosition);

    createActions();

    // On the empty page, while no file is open: Open, big and in the middle, for whoever does not
    // know where to look for it (on a phone above all), and under it the files opened lately (as
    // trackrideviz has them)
    m_startPage = new QWidget(m_view);
    m_openButton = new QPushButton(tr("Open a Markdown File..."), m_startPage);
    m_openButton->setStyleSheet(QStringLiteral("QPushButton { padding: 14px 28px; }"));
    QFont openFont = m_openButton->font();
    openFont.setPointSizeF(openFont.pointSizeF() * openButtonScale);
    m_openButton->setFont(openFont);
    m_openButton->setCursor(Qt::PointingHandCursor);
    connect(m_openButton, &QPushButton::clicked, this, &MainWindow::open);
    m_recentTitle = new QLabel(tr("Recent"), m_startPage);
    QFont titleFont = m_recentTitle->font();
    titleFont.setBold(true);
    m_recentTitle->setFont(titleFont);
    m_recentList = new QListWidget(m_startPage);
    m_recentList->setFrameShape(QFrame::NoFrame);
    m_recentList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_recentList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_recentList->setTextElideMode(Qt::ElideMiddle);
    // each file apart from the next, not one block of text
    m_recentList->setStyleSheet(QStringLiteral("QListWidget::item { padding: 6px 2px; border-bottom: 1px solid palette(mid); }"));
    connect(m_recentList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        const QString path = item->data(Qt::UserRole).toString();
        // one that is gone leaves the list, once told
        if (maybeSave() && !openFile(path)) {
            removeRecentFile(path);
            // made again after this click is done with: its item is deleted then
            QMetaObject::invokeMethod(this, &MainWindow::refreshStartPage, Qt::QueuedConnection);
        }
    });
    auto *startLayout = new QVBoxLayout(m_startPage);
    startLayout->setContentsMargins(QMargins());
    startLayout->addWidget(m_openButton, 0, Qt::AlignHCenter);
    startLayout->addSpacing(startPageSpacing);
    startLayout->addWidget(m_recentTitle);
    startLayout->addWidget(m_recentList);
    m_startPage->hide();
    m_view->installEventFilter(this);

    if (m_phone)
        setupPhoneLayout();
    loadSettings();
    // once a day, a while after the start, when this copy knows which release it is
    const QDateTime lastCheck = QSettings().value(QString::fromLatin1(lastCheckKey)).toDateTime();
    if (!ReleaseCheck::currentTag().isEmpty() && QSettings().value(QString::fromLatin1(dailyCheckKey), true).toBool()
        && (!lastCheck.isValid() || lastCheck.secsTo(QDateTime::currentDateTime()) > updateCheckHours * 3600)) {
        QTimer::singleShot(updateCheckDelayMs, this, [this] { checkForUpdates(false); });
    }
    m_viewStale = true;  // the empty page, in the theme's colours, drawn when shown
    updateCounts(QString());
    setMode(Mode::Rendered);
    updateTitle();
}

QString MainWindow::markdownFilter()
{
#ifdef Q_OS_ANDROID
    // Android's picker takes the filter for file types, and many of its places call a .md file
    // application/octet-stream: greyed out, it could not be chosen
    return QString();
#endif
    QStringList patterns;
    for (const QString &suffix : MarkdownRenderer::fileSuffixes()) {
        if (suffix != QStringLiteral("txt"))
            patterns.append(QStringLiteral("*.") + suffix);
    }
    return tr("Markdown (%1);;Text (*.txt);;All files (*)").arg(patterns.join(u' '));
}

void MainWindow::createActions()
{
    // ---------------------------------------------------------------- File
    QMenu *file = menuBar()->addMenu(tr("&File"));
    QAction *newAction = menuAction(file, QIcon::fromTheme(QStringLiteral("document-new")), tr("&New"),
                                    QKeySequence::New, this, &MainWindow::newDocument);
    QAction *openAction = m_openAction = menuAction(file, QIcon::fromTheme(QStringLiteral("document-open")), tr("&Open..."),
                                     QKeySequence::Open, this, &MainWindow::open);
    // filled each time it opens: always the list as it is now, also after another window changed it
    m_recentMenu = file->addMenu(tr("Open &Recent"));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::fillRecentMenu);
    menuAction(file, QIcon::fromTheme(QStringLiteral("view-refresh")), tr("Re&load"), QKeySequence::Refresh,
               this, &MainWindow::reload);
    file->addSeparator();
    QAction *saveAction = menuAction(file, QIcon::fromTheme(QStringLiteral("document-save")), tr("&Save"),
                                     QKeySequence::Save, this, &MainWindow::save);
    menuAction(file, QIcon::fromTheme(QStringLiteral("document-save-as")), tr("Save &As..."),
               QKeySequence::SaveAs, this, &MainWindow::saveAs);
    // saved with Linux's line ends, whatever the file had, unless Windows' are chosen here
    QMenu *lineEnds = file->addMenu(tr("Line &Endings"));
    m_lineEndGroup = new QActionGroup(this);
    m_lfAction = lineEnds->addAction(tr("&Linux (LF)"), this, [this] { setCrlf(false); });
    m_crlfAction = lineEnds->addAction(tr("&Windows (CR LF)"), this, [this] { setCrlf(true); });
    for (QAction *action : {m_lfAction, m_crlfAction}) {
        action->setCheckable(true);
        m_lineEndGroup->addAction(action);
    }
    m_lfAction->setChecked(true);
    file->addSeparator();
    file->addAction(tr("Export &HTML..."), this, &MainWindow::exportHtml);
    file->addAction(QIcon::fromTheme(QStringLiteral("document-export")), tr("Export &PDF..."), this,
                    &MainWindow::exportPdf);
    file->addSeparator();
    // Close puts the document away and leaves the window; Quit ends the program (every window
    // of it, when files were opened in several from the command line)
    menuAction(file, QIcon::fromTheme(QStringLiteral("document-close")), tr("&Close"), QKeySequence::Close,
               this, &MainWindow::closeDocument);
    menuAction(file, QIcon::fromTheme(QStringLiteral("application-exit")), tr("&Quit"), QKeySequence::Quit,
               qApp, &QApplication::closeAllWindows);

    // ---------------------------------------------------------------- Edit
    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    menuAction(edit, QIcon::fromTheme(QStringLiteral("edit-undo")), tr("&Undo"), QKeySequence::Undo,
               m_editor, &QPlainTextEdit::undo);
    menuAction(edit, QIcon::fromTheme(QStringLiteral("edit-redo")), tr("&Redo"), QKeySequence::Redo,
               m_editor, &QPlainTextEdit::redo);
    edit->addSeparator();
    // the source's own Ctrl+C goes first when it has the focus
    menuAction(edit, QIcon::fromTheme(QStringLiteral("edit-copy")), tr("&Copy"), QKeySequence::Copy, this,
               &MainWindow::copy);
    edit->addSeparator();
    m_findAction = menuAction(edit, QIcon::fromTheme(QStringLiteral("edit-find")), tr("&Find..."),
                              QKeySequence::Find, this, &MainWindow::showFindBar);
    menuAction(edit, tr("Find &Next"), QKeySequence::FindNext, this, [this] { find(Direction::Forward); });
    menuAction(edit, tr("Find Pre&vious"), QKeySequence::FindPrevious, this, [this] { find(Direction::Backward); });
    edit->addSeparator();
    menuAction(edit, QIcon::fromTheme(QStringLiteral("preferences-system")), tr("&Preferences..."),
               QKeySequence(Qt::CTRL | Qt::Key_Comma), this, &MainWindow::preferences)
        ->setMenuRole(QAction::PreferencesRole);

    // ---------------------------------------------------------------- View
    QMenu *view = menuBar()->addMenu(tr("&View"));
    m_viewMenu = view;
    m_modeGroup = new QActionGroup(this);
    m_renderedAction = menuAction(view, tr("&Rendered"), QKeySequence(Qt::CTRL | Qt::Key_1), this,
                                  [this] { m_phone ? showOnPhone(Mode::Rendered) : setMode(Mode::Rendered); });
    m_splitAction = menuAction(view, tr("S&plit"), QKeySequence(Qt::CTRL | Qt::Key_2), this,
                               [this] { setMode(Mode::Split); });
    m_sourceAction = menuAction(view, tr("&Source"), QKeySequence(Qt::CTRL | Qt::Key_3), this,
                                [this] { m_phone ? showOnPhone(Mode::Source) : setMode(Mode::Source); });
    for (QAction *action : {m_renderedAction, m_splitAction, m_sourceAction}) {
        action->setCheckable(true);
        m_modeGroup->addAction(action);
    }
    m_renderedAction->setToolTip(tr("The document alone, to read (Ctrl+1)"));
    m_splitAction->setToolTip(tr("Source and document side by side (Ctrl+2)"));
    m_sourceAction->setToolTip(tr("The Markdown source alone (Ctrl+3)"));
    menuAction(view, tr("Toggle &Editing"), QKeySequence(Qt::CTRL | Qt::Key_E), this, &MainWindow::toggleEditing);
    view->addSeparator();
    m_contentsAction = m_contentsDock->toggleViewAction();
    m_contentsAction->setText(tr("&Contents"));
    m_contentsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_T));
    m_contentsAction->setIcon(QIcon::fromTheme(QStringLiteral("view-list-tree")));
    m_contentsAction->setToolTip(tr("The headings beside the document (Ctrl+T)"));
    view->addAction(m_contentsAction);
    view->addSeparator();
    // the source's text or the contents' where they have the focus, else the document's
    enum class ZoomTarget { Document, Source, Contents };
    const auto zoomTarget = [this] {
        QWidget *focus = QApplication::focusWidget();
        if (focus && (focus == m_editor || m_editor->isAncestorOf(focus)))
            return ZoomTarget::Source;
        if (focus && (focus == m_contents || m_contents->isAncestorOf(focus)))
            return ZoomTarget::Contents;
        return ZoomTarget::Document;
    };
    const auto zoom = [this, zoomTarget](int steps) {
        switch (zoomTarget()) {
        case ZoomTarget::Source: m_editor->zoomBy(std::pow(TextZoom::step, steps)); break;
        case ZoomTarget::Contents: m_contents->zoomBy(std::pow(TextZoom::step, steps)); break;
        case ZoomTarget::Document: m_view->zoomBy(steps); break;
        }
    };
    menuAction(view, QIcon::fromTheme(QStringLiteral("zoom-in")), tr("Zoom &In"), QKeySequence::ZoomIn, this,
               [zoom] { zoom(1); });
    menuAction(view, QIcon::fromTheme(QStringLiteral("zoom-out")), tr("Zoom &Out"), QKeySequence::ZoomOut, this,
               [zoom] { zoom(-1); });
    menuAction(view, QIcon::fromTheme(QStringLiteral("zoom-original")), tr("&Actual Size"),
               QKeySequence(Qt::CTRL | Qt::Key_0), this, [this, zoomTarget] {
                   switch (zoomTarget()) {
                   case ZoomTarget::Source: m_editor->resetZoom(); break;
                   case ZoomTarget::Contents: m_contents->resetZoom(); break;
                   case ZoomTarget::Document: m_view->setZoom(1.0); break;
                   }
               });
    view->addSeparator();
    m_lineNumbersAction = view->addAction(tr("Line &Numbers"));
    m_lineNumbersAction->setCheckable(true);
    m_lineNumbersAction->setToolTip(tr("The numbers of the source's lines beside it"));
    connect(m_lineNumbersAction, &QAction::toggled, m_editor, &SourceEditor::setLineNumbersVisible);
    m_limitWidthAction = view->addAction(tr("&Limit Text Width"));
    m_limitWidthAction->setCheckable(true);
    m_limitWidthAction->setToolTip(tr("Lines no longer than a page's, however wide the window"));
    connect(m_limitWidthAction, &QAction::toggled, this,
            [this](bool on) { m_view->setMaxTextWidth(on ? DocumentView::defaultMaxTextWidth : 0); });

    QMenu *rawHtml = view->addMenu(tr("HTML in the &Text"));
    m_rawHtmlGroup = new QActionGroup(this);
    const QList<std::pair<QString, MarkdownRenderer::RawHtml>> rawHtmlModes = {
        {tr("&Known Tags Only (others shown as written)"), MarkdownRenderer::RawHtml::KnownTags},
        {tr("&All, as CommonMark (unknown tags hidden)"), MarkdownRenderer::RawHtml::All},
        {tr("&None (all shown as written)"), MarkdownRenderer::RawHtml::None},
    };
    for (const auto &[text, value] : rawHtmlModes) {
        QAction *action = rawHtml->addAction(text);
        action->setCheckable(true);
        action->setData(int(value));
        m_rawHtmlGroup->addAction(action);
    }
    connect(m_rawHtmlGroup, &QActionGroup::triggered, this, [this](QAction *action) {
        MarkdownRenderer::Options options = m_view->renderOptions();
        options.rawHtml = MarkdownRenderer::RawHtml(action->data().toInt());
        m_view->setRenderOptions(options);
    });

    view->addSeparator();
    m_openRenderedAction = view->addAction(tr("Open Files &Rendered"));
    m_openRenderedAction->setCheckable(true);
    m_openRenderedAction->setToolTip(tr("A file opens as the document, to be read; otherwise as it was last shown"));

    // ---------------------------------------------------------------- Help
    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(QIcon::fromTheme(QStringLiteral("help-about")), tr("&About"), this, &MainWindow::about);
    help->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), tr("Check for &Updates..."), this,
                    [this] { checkForUpdates(true); });
    m_updateAction = help->addAction(QIcon::fromTheme(QStringLiteral("go-next")), QString(), this,
                                     &MainWindow::showNewRelease);
    m_updateAction->setVisible(false);
    // only a release build looks by itself, so only there can it be turned off
    if (!ReleaseCheck::currentTag().isEmpty()) {
        QAction *daily = help->addAction(tr("Look for Updates Once a &Day"));
        daily->setCheckable(true);
        daily->setChecked(QSettings().value(QString::fromLatin1(dailyCheckKey), true).toBool());
        connect(daily, &QAction::toggled, this, [](bool on) { QSettings().setValue(QString::fromLatin1(dailyCheckKey), on); });
    }
    help->addSeparator();
    const auto addLink = [help](const QIcon &icon, const QString &text, const char *url) {
        connect(help->addAction(icon, text), &QAction::triggered, help,
                [url]() { QDesktopServices::openUrl(QUrl(QString::fromLatin1(url))); });
    };
    addLink(QIcon::fromTheme(QStringLiteral("dialog-warning")), tr("Report a &Problem"), issuesUrl);
    addLink(QIcon(QStringLiteral(":/images/flag-ukraine.png")), tr("Support &Ukraine"), supportUkraineUrl);
    help->addSeparator();
    help->addAction(tr("About &Qt"), qApp, &QApplication::aboutQt);

    // ---------------------------------------------------------------- tool bar
    QToolBar *bar = addToolBar(tr("Main"));
    m_mainBar = bar;
    bar->setObjectName(QStringLiteral("mainToolBar"));
    bar->setMovable(false);
    bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    bar->addAction(newAction);
    bar->addAction(openAction);
    bar->addAction(saveAction);
    bar->addSeparator();
    bar->addAction(m_contentsAction);
    bar->addSeparator();
    // the modes as words: what they are is clearer so than as pictures
    for (QAction *action : {m_renderedAction, m_splitAction, m_sourceAction}) {
        bar->addAction(action);
        if (auto *button = qobject_cast<QToolButton *>(bar->widgetForAction(action)))
            button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    }
}

void MainWindow::createFindBar()
{
    m_findBar = new QWidget(this);
    m_findBar->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *layout = new QHBoxLayout(m_findBar);
    layout->setContentsMargins(6, 3, 6, 3);

    m_findEdit = new QLineEdit(m_findBar);
    m_findEdit->setPlaceholderText(tr("Find"));
    m_findEdit->setClearButtonEnabled(true);

    auto button = [this](const QString &icon, const QString &text) {
        auto *b = new QToolButton(m_findBar);
        b->setIcon(QIcon::fromTheme(icon));
        b->setText(text);
        b->setToolTip(text);
        b->setAutoRaise(true);
        return b;
    };
    QToolButton *previous = button(QStringLiteral("go-up"), tr("Previous"));
    QToolButton *next = button(QStringLiteral("go-down"), tr("Next"));
    QToolButton *close = button(QStringLiteral("window-close"), tr("Close"));

    layout->addWidget(m_findEdit, 1);
    layout->addWidget(previous);
    layout->addWidget(next);
    layout->addStretch();
    layout->addWidget(close);

    connect(m_findEdit, &QLineEdit::returnPressed, this, [this] {
        find(QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier) ? Direction::Backward : Direction::Forward);
    });
    connect(previous, &QToolButton::clicked, this, [this] { find(Direction::Backward); });
    connect(next, &QToolButton::clicked, this, [this] { find(Direction::Forward); });
    connect(close, &QToolButton::clicked, m_findBar, &QWidget::hide);
    auto *escape = new QAction(m_findBar);
    escape->setShortcut(Qt::Key_Escape);
    escape->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QAction::triggered, m_findBar, &QWidget::hide);
    m_findBar->addAction(escape);
    m_findBar->hide();
}

void MainWindow::loadSettings()
{
    QSettings settings;
    if (m_phone) {
        resize(phoneWindowSize);  // a phone fills its screen with it anyway
    } else {
        if (!restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray()))
            resize(defaultWindowSize);
        restoreState(settings.value(QStringLiteral("window/state")).toByteArray());
    }
    if (!m_splitter->restoreState(settings.value(QStringLiteral("window/splitter")).toByteArray()))
        m_splitter->setSizes({1, 1});
    // On a phone the line between the source and the document is shown where it is dragged, and
    // the two drawn at their new sizes once it is let go: resized with each step of a finger, both
    // were laid out again and kept in step each time, and the line moved in jerks. (After the
    // state above, which has its own say in this.)
    if (m_phone) {
        m_splitter->setOpaqueResize(false);
        // and wide enough for a fingertip to take (the state has its say in this too)
        m_splitter->setHandleWidth(phoneSplitterHandle);
    }
    if (settings.value(QStringLiteral("view/editMode")).toString() == QStringLiteral("source"))
        m_editMode = Mode::Source;

    // the view's setters draw only for a change: no drawing here for the defaults
    m_openRenderedAction->setChecked(settings.value(QStringLiteral("view/openRendered"), true).toBool());
    m_limitWidthAction->setChecked(settings.value(QStringLiteral("view/limitWidth"), true).toBool());
    m_lineNumbersAction->setChecked(settings.value(QStringLiteral("view/lineNumbers"), true).toBool());
    m_editor->setLineNumbersVisible(m_lineNumbersAction->isChecked());
    m_view->setMaxTextWidth(m_limitWidthAction->isChecked() ? DocumentView::defaultMaxTextWidth : 0);
    m_view->setZoom(settings.value(QStringLiteral("view/zoom"), 1.0).toDouble());
    // the source's and the contents' text as made larger or smaller last
    for (auto [widget, key] : {std::pair<QWidget *, const char *>{m_editor, "view/sourceTextSize"},
                               std::pair<QWidget *, const char *>{m_contents, "view/contentsTextSize"}}) {
        const double size = settings.value(QString::fromLatin1(key)).toDouble();
        if (size >= TextZoom::minPointSize && size <= TextZoom::maxPointSize) {
            QFont font = widget->font();
            font.setPointSizeF(size);
            widget->setFont(font);
        }
    }

    MarkdownRenderer::Options options;
    options.rawHtml = enumSetting(settings, QStringLiteral("render/rawHtml"), MarkdownRenderer::RawHtml::KnownTags,
                                  MarkdownRenderer::RawHtml::None);
    m_view->setRenderOptions(options);
    for (QAction *action : m_rawHtmlGroup->actions())
        action->setChecked(action->data().toInt() == int(options.rawHtml));
}

void MainWindow::saveSettings() const
{
    QSettings settings;
    if (!m_phone) {  // the desktop's window is kept as it was
        settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
        settings.setValue(QStringLiteral("window/state"), saveState());
        settings.setValue(QStringLiteral("window/splitter"), m_splitter->saveState());
    }
    if (!m_phone) {  // a phone's modes are its own: Split only when wide
        settings.setValue(QStringLiteral("view/editMode"),
                          m_editMode == Mode::Source ? QStringLiteral("source") : QStringLiteral("split"));
        settings.setValue(QStringLiteral("view/lastMode"), int(m_mode));
    }
    settings.setValue(QStringLiteral("view/openRendered"), m_openRenderedAction->isChecked());
    settings.setValue(QStringLiteral("view/limitWidth"), m_limitWidthAction->isChecked());
    settings.setValue(QStringLiteral("view/lineNumbers"), m_lineNumbersAction->isChecked());
    settings.setValue(QStringLiteral("view/zoom"), m_view->zoomFactor());
    // only a size made larger or smaller: else the system's is kept following
    const auto saveSize = [&settings](const QString &key, double size, double usual) {
        if (qFuzzyCompare(size, usual))
            settings.remove(key);
        else
            settings.setValue(key, size);
    };
    saveSize(QStringLiteral("view/sourceTextSize"), m_editor->font().pointSizeF(),
             QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSizeF());
    saveSize(QStringLiteral("view/contentsTextSize"), m_contents->font().pointSizeF(),
             QApplication::font(m_contents).pointSizeF());
    settings.setValue(QStringLiteral("render/rawHtml"), int(m_view->renderOptions().rawHtml));
}

bool MainWindow::loadFile(const QString &path, QString *error)
{
    QByteArray data;
    if (!TextFile::read(path, &data, error))
        return false;
    m_diskHash = qHash(data);
    const TextFile::Decoded decoded = TextFile::decode(data);
    setText(decoded);
    setCurrentFile(canonicalPath(path));
    // drawn when it is shown (openFile shows it); --pdf never draws it at all
    return true;
}

bool MainWindow::openFile(const QString &path, const QString &fragment)
{
    QString error;
    if (!loadFile(path, &error)) {
        showError(tr("Open"), tr("Cannot open %1:\n%2").arg(nativePath(path), error));
        return false;
    }
    addRecentFile(m_path);
    if (m_fileHadCrlf) {
        statusBar()->showMessage(tr("Windows line endings: saved with Linux ones (File > Line Endings)"), longMessageMs);
    }

    // the view is drawn as it is shown (here, or when the window is); the heading asked for is
    // gone to then, or now in the source when only the source is shown
    m_pendingFragment = fragment;
    if (m_openRenderedAction->isChecked())
        setMode(Mode::Rendered);
    else
        setMode(enumSetting(QSettings(), QStringLiteral("view/lastMode"), Mode::Rendered, Mode::Source));
    if (m_mode == Mode::Source && !m_pendingFragment.isEmpty()) {
        for (const MarkdownRenderer::Heading &heading : m_contents->headings()) {
            if (heading.id == m_pendingFragment) {
                const int line = heading.line;
                QTimer::singleShot(0, this, [this, id = heading.id, line] { goToHeading(id, line); });
                break;
            }
        }
        m_pendingFragment.clear();
    }

    if (m_unreadable) {
        // once the window is there to be seen with it (from the command line it is shown after)
        QTimer::singleShot(0, this, [this] { warnUnreadable(); });
    }
    return true;
}

void MainWindow::openFromSystem(const QString &path)
{
    if (maybeSave())
        openFile(path);
}

void MainWindow::warnUnreadable()
{
    QMessageBox box(QMessageBox::Warning, tr("Open"),
                    tr("%1 is not UTF-8 text: what could not be read is shown as �.\n\n"
                       "It is shown read-only, so that saving cannot put those marks into it for good. "
                       "Save As writes a UTF-8 copy as it is shown.")
                        .arg(displayName(m_path)),
                    QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}

void MainWindow::setText(const TextFile::Decoded &decoded)
{
    m_format = decoded.format;
    m_fileHadCrlf = decoded.format.crlf;
    m_format.crlf = false;
    m_lfAction->setChecked(true);
    m_unreadable = !decoded.valid;
    m_editTimer.stop();
    // The source's colours only where it is seen: over a whole long file they cost more than
    // reading it. The text is set before the file is known: one drawing, of the new file from
    // its top.
    m_highlighter->setDocument(nullptr);
    {
        const QSignalBlocker blocker(m_editor);
        m_editor->setPlainText(decoded.text);
    }
    if (m_mode != Mode::Rendered)
        m_highlighter->setDocument(m_editor->document());
    m_editor->setReadOnly(m_unreadable);
    m_editor->document()->setModified(false);
    // the title's mark too: emptying the editor marks it, and a document that is already
    // unmodified does not say so again
    setWindowModified(false);
    m_viewStale = true;
    updateHeadings(decoded.text);
    updateCounts(decoded.text);
    updateOpenButton();
}

void MainWindow::setCrlf(bool crlf)
{
    if (crlf == m_format.crlf)
        return;
    m_format.crlf = crlf;
    // a change to the file, to be saved
    m_editor->document()->setModified(true);
}

void MainWindow::applyReload(const QByteArray &data)
{
    m_diskHash = qHash(data);
    const bool wasUnreadable = m_unreadable;
    // the place in both stays where it was
    const int editorPosition = m_editor->verticalScrollBar()->value();
    QTextCursor cursor = m_editor->textCursor();
    const int cursorPosition = cursor.position();
    const TextFile::Decoded decoded = TextFile::decode(data);
    const bool crlf = m_format.crlf;  // as chosen for this file, not as found in it
    setText(decoded);
    m_format.crlf = crlf;
    (crlf ? m_crlfAction : m_lfAction)->setChecked(true);
    cursor.setPosition((std::min)(cursorPosition, m_editor->document()->characterCount() - 1));
    m_editor->setTextCursor(cursor);
    m_editor->verticalScrollBar()->setValue(editorPosition);
    textChanged(decoded.text);
    updatePosition();
    if (m_unreadable && !wasUnreadable)
        warnUnreadable();
}

void MainWindow::showError(const QString &title, const QString &text)
{
    // plain text: a file name such as "<b>x.md" stays a name
    QMessageBox box(QMessageBox::Warning, title, text, QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}

QString MainWindow::exportPath(const QString &title, const QString &suffix, const QString &filter)
{
    // beside the file; an Android document has no folder, and the system's dialog chooses one
    const QFileInfo base(m_path.isEmpty() ? QDir::homePath() + QStringLiteral("/untitled")
                         : TextFile::isDocumentUri(m_path) ? QDir::homePath() + u'/' + displayName(m_path)
                                                           : m_path);
    return QFileDialog::getSaveFileName(this, title, base.path() + u'/' + base.completeBaseName() + u'.' + suffix, filter);
}

void MainWindow::updateOpenButton()
{
    if (!m_startPage)
        return;
    const bool empty = m_path.isEmpty() && m_editor->document()->isEmpty();
    // the files listed as it comes up (each looked for on the disk), not with each resize
    if (empty && m_startPage->isHidden())
        fillRecentStart();
    m_startPage->setVisible(empty);
    placeStartPage();
}

void MainWindow::placeStartPage()
{
    if (!m_startPage || m_startPage->isHidden())
        return;
    const QRect area = m_view->rect();
    m_startPage->setFixedWidth(std::clamp(area.width() - 2 * startPageMargin, 0, startPageWidth));
    if (m_recentList->count() > 0) {
        // all of them, as long as they take less than half the page
        const int rows = m_recentList->sizeHintForRow(0) * m_recentList->count() + 2 * m_recentList->frameWidth();
        m_recentList->setFixedHeight((std::min)(rows, area.height() / 2));
    }
    m_startPage->adjustSize();
    m_startPage->move(area.center() - m_startPage->rect().center());
    m_startPage->raise();
}

void MainWindow::refreshStartPage()
{
    if (!m_startPage || m_startPage->isHidden())
        return;
    fillRecentStart();
    placeStartPage();
}

void MainWindow::fillRecentStart()
{
    m_recentList->clear();
    const QStringList files = QSettings().value(QStringLiteral("recentFiles")).toStringList();
    for (const QString &path : files) {
        if (m_recentList->count() == recentShown)
            break;
        // an Android document cannot be looked for; a file that is gone is left out
        const bool document = TextFile::isDocumentUri(path);
        if (!document && !QFileInfo::exists(path))
            continue;
        const QString folder = document ? QString() : QDir::toNativeSeparators(QFileInfo(path).absolutePath());
        auto *item = new QListWidgetItem(folder.isEmpty() ? displayName(path) : displayName(path) + u'\n' + folder,
                                         m_recentList);
        item->setData(Qt::UserRole, path);
        item->setToolTip(nativePath(path));
    }
    const int count = m_recentList->count();
    m_recentTitle->setVisible(count > 0);
    m_recentList->setVisible(count > 0);
}

void MainWindow::setMode(Mode mode)
{
    // From the view alone to the source beside it: the source comes to what was being read, and
    // the view stays there (it would follow the source, wherever that was, often the top). Once
    // the source is shown and laid out it can be scrolled; until then the view does not follow.
    if (m_mode == Mode::Rendered && mode == Mode::Split && isVisible() && !m_viewStale) {
        const double top = m_view->topLine();
        m_editorFollowsView = true;
        QTimer::singleShot(0, this, [this, top] {
            setEditorTopLine(top);
            m_editorFollowsView = false;
        });
    }
    m_mode = mode;
    if (mode != Mode::Rendered)
        m_editMode = mode;
    m_editor->setVisible(mode != Mode::Rendered);
    m_view->setVisible(mode != Mode::Source);
    m_renderedAction->setChecked(mode == Mode::Rendered);
    m_splitAction->setChecked(mode == Mode::Split);
    m_sourceAction->setChecked(mode == Mode::Source);
    // coloured once it is seen, and no longer when it is not
    const bool sourceShown = mode != Mode::Rendered;
    if (sourceShown != (m_highlighter->document() != nullptr))
        m_highlighter->setDocument(sourceShown ? m_editor->document() : nullptr);

    // the source changed while the view was hidden
    renderViewIfStale();
    updatePosition();
    updateContentsPosition();
    (mode == Mode::Rendered ? static_cast<QWidget *>(m_view) : m_editor)->setFocus();
}

void MainWindow::toggleEditing()
{
    if (m_mode == Mode::Rendered)  // to the selection, or to what was being read
        goToSource(m_view->selectedText().isEmpty() ? ViewPlace::Top : ViewPlace::Pressed);
    else
        setMode(Mode::Rendered);
}

void MainWindow::goToSource(ViewPlace place)
{
    if (m_mode != Mode::Rendered) {
        showViewInSource(place);
        return;
    }
    setMode(m_editMode);
    // once the source, shown only now, is laid out and can be scrolled
    QTimer::singleShot(0, this, [this, place] { showViewInSource(place); });
}

void MainWindow::editPaused()
{
    const QString text = m_editor->toPlainText();
    updateCounts(text);
    textChanged(text);
}

void MainWindow::textChanged(const QString &text)
{
    // nobody sees the view while only the source is shown, or before the window is: drawn when it is
    if (viewShown()) {
        renderView(text);
    } else {
        m_viewStale = true;
        updateHeadings(text);
    }
}

bool MainWindow::viewShown() const
{
    return m_mode != Mode::Source && isVisible();
}

void MainWindow::renderViewIfStale()
{
    if (m_viewStale && viewShown())
        renderView(m_editor->toPlainText());
}

void MainWindow::renderView(const QString &text)
{
    m_editTimer.stop();
    m_viewStale = false;
    m_view->setMarkdown(text.toUtf8(), documentUrl());
    if (!m_pendingFragment.isEmpty()) {
        m_view->scrollToAnchor(m_pendingFragment);
        m_pendingFragment.clear();
    } else {
        // what is typed stays in sight in the view, however the blocks grew
        syncViewToEditor();
    }
}

void MainWindow::updateHeadings(const QString &text)
{
    // the parser alone: cheap, and nothing to draw
    MarkdownRenderer::Map map;
    MarkdownRenderer::toHtml(text.toUtf8(), m_view->renderOptions(), &map);
    m_contents->setHeadings(map.headings);
    updateContentsPosition();
}

QUrl MainWindow::documentUrl() const
{
    // an Android document has nothing beside it that the program may read: no pictures from there
    return m_path.isEmpty() || TextFile::isDocumentUri(m_path) ? QUrl::fromLocalFile(QDir::currentPath() + u'/')
                                                               : QUrl::fromLocalFile(m_path);
}

void MainWindow::syncViewToEditor()
{
    if (m_mode != Mode::Split || m_editorFollowsView)
        return;
    // the line at the top of the source at the top of the view
    QScrollBar *bar = m_view->verticalScrollBar();
    int y = m_view->lineY(editorTopLine());
    // over the source's last page, the view comes to its end too, however much is left there
    const QScrollBar *source = m_editor->verticalScrollBar();
    const int lastPage = (std::max)(source->maximum() - source->pageStep(), 0);
    if (source->maximum() > 0 && source->value() > lastPage && y < bar->maximum()) {
        const double t = double(source->value() - lastPage) / (source->maximum() - lastPage);
        y += qRound((bar->maximum() - y) * t);
    }
    bar->setValue(y);
}

double MainWindow::editorTopLine() const
{
    // the source scrolls by lines as drawn: a long line wrapped is several
    const int value = m_editor->verticalScrollBar()->value();
    const QTextBlock block = m_editor->document()->findBlockByLineNumber(value);
    if (!block.isValid())
        return 0;
    // with the part of a line a finger has moved it, where that is shown
    const double pan = m_editor->hasPixelShift() ? m_editorPan : 0;
    return block.blockNumber() + (value - block.firstLineNumber() + pan) / (std::max)(block.lineCount(), 1);
}

void MainWindow::setEditorTopLine(double line)
{
    const QTextBlock block = m_editor->document()->findBlockByNumber(int(line));
    if (!block.isValid())
        return;
    const double fraction = line - block.blockNumber();
    m_editorPan = 0;
    m_editor->setPixelShift(0);
    m_editor->verticalScrollBar()->setValue(block.firstLineNumber() + qRound(fraction * (std::max)(block.lineCount(), 1)));
}

void MainWindow::showViewInSource(ViewPlace place)
{
    static const QRegularExpression spaces(QStringLiteral("\\s+"));

    QTextDocument *document = m_editor->document();
    const double topLine = m_view->topLine();
    const DocumentView::SourceRange range = place == ViewPlace::Pressed
        ? m_view->pressedSource()
        : DocumentView::SourceRange{int(std::ceil(topLine)), -1};
    const QTextBlock block = document->findBlockByNumber(range.line);
    if (range.line < 0 || !block.isValid())
        return;
    const QTextBlock next = document->findBlockByNumber(range.nextLine);
    const int end = range.nextLine > range.line && next.isValid() ? next.position() : document->characterCount();

    // The selected text in the source: its start in the block's text, its end after it (a
    // selection can go on over other blocks). Searched as one piece (Qt's own search goes line by
    // line): words in order with whatever the source has between them (spaces, line breaks, **,
    // `, a link's target). The first word may be the end of one only, as the last may be the start
    // of one: a selection can begin and end in the middle of words.
    QTextCursor cursor(block);
    const QString selected = place == ViewPlace::Pressed ? m_view->selectedText().trimmed() : QString();
    const QStringList words = selected.split(spaces, Qt::SkipEmptyParts);
    // Exactly, when the view knows it: each run of its text says where in the source it starts.
    // Only while the view shows what the source has (not between a key and the view's drawing).
    int exactFrom = -1;
    int exactTo = -1;
    if (!words.isEmpty() && !m_viewStale && !m_editTimer.isActive()
        && m_view->selectionInSource(&exactFrom, &exactTo)) {
        const int last = document->characterCount() - 1;
        cursor.setPosition(std::clamp(exactFrom, 0, last));
        cursor.setPosition(std::clamp(exactTo, 0, last), QTextCursor::KeepAnchor);
    } else if (!words.isEmpty()) {
        const auto textBetween = [document](int from, int to) {
            QTextCursor range(document);
            range.setPosition(from);
            range.setPosition((std::min)(to, document->characterCount() - 1), QTextCursor::KeepAnchor);
            return range.selectedText().replace(QChar::ParagraphSeparator, u'\n');
        };
        const auto pattern = [](const QStringList &part) {
            QStringList escaped;
            for (const QString &word : part)
                escaped.append(QRegularExpression::escape(word));
            // between two words of the view, only what the source has there that is not drawn as
            // a word: spaces and line breaks, **, _, ~, `, [ ], a tag, a link's target, an entity
            static const QString gap = QStringLiteral(
                "(?:\\s|[*_~`\\[\\]!]|<[^<>\\n]{0,200}>|\\]\\([^)\\n]{0,300}\\)|&[#\\w]{1,10};)+");
            return QRegularExpression(escaped.join(gap), QRegularExpression::UseUnicodePropertiesOption);
        };

        // the start: the first words (fewer, or one whole word, if they are not found)
        const QString blockText = textBetween(block.position(), end);
        QList<QRegularExpression> starts;
        for (const qsizetype count : {qsizetype(6), qsizetype(3), qsizetype(2)}) {
            if (words.size() >= count || (count == 6 && words.size() > 1))
                starts.append(pattern(words.mid(0, count)));
        }
        for (const QString &word : words.mid(0, 2)) {
            starts.append(QRegularExpression(QStringLiteral("\\b") + QRegularExpression::escape(word) + QStringLiteral("\\b"),
                                             QRegularExpression::UseUnicodePropertiesOption));
        }
        QRegularExpressionMatch first;
        for (const QRegularExpression &re : std::as_const(starts)) {
            first = re.match(blockText);
            if (first.hasMatch())
                break;
        }
        if (first.hasMatch()) {
            const int from = block.position() + int(first.capturedStart());
            int to = block.position() + int(first.capturedEnd());
            // the end: the last words, after the start, no further than the selection could reach
            if (words.size() > 6) {
                const int reach = int(selected.size()) * 3 + 200;
                const QString after = textBetween(to, to + reach);
                // the last words, but none of the first six, which were found already
                const QRegularExpressionMatch last = pattern(words.mid((std::max)(qsizetype(6), words.size() - 4))).match(after);
                if (last.hasMatch())
                    to += int(last.capturedEnd());
            }
            cursor.setPosition(from);
            cursor.setPosition(to, QTextCursor::KeepAnchor);
        }
    }

    // the source lined up with the view as the view follows it, so that scrolling the source
    // after goes on from here without a jump; the view does not move
    m_editorFollowsView = true;
    m_editor->setTextCursor(cursor);
    setEditorTopLine(topLine);
    if (!m_editor->viewport()->rect().contains(m_editor->cursorRect()))
        m_editor->ensureCursorVisible();  // the source is longer here than the view
    m_editorFollowsView = false;
}

void MainWindow::goToHeading(const QString &id, int line)
{
    // in both, each with the heading at its top: as the view follows the source
    if (m_mode != Mode::Source)
        m_view->scrollToAnchor(id);
    if (m_mode != Mode::Rendered && line >= 0) {
        m_editorFollowsView = true;
        m_editor->setTextCursor(QTextCursor(m_editor->document()->findBlockByNumber(line)));
        setEditorTopLine(line);
        m_editorFollowsView = false;
    }
}

void MainWindow::updateContentsPosition()
{
    if (contentsShown())
        m_contents->setCurrentLine(m_mode == Mode::Source ? editorTopLine() : m_view->topLine());
}

void MainWindow::highlightCurrentLine()
{
    // The line of the cursor, marked: seen also when the source has not the focus (after a click
    // in the view, the cursor is there but does not blink)
    const QPalette pal = m_editor->palette();
    QColor color = pal.color(QPalette::Highlight);
    color.setAlpha(pal.color(QPalette::Base).lightness() < 128 ? lineHighlightAlphaDark : lineHighlightAlphaLight);
    QTextEdit::ExtraSelection line;
    line.format.setBackground(color);
    line.format.setProperty(QTextFormat::FullWidthSelection, true);
    line.cursor = m_editor->textCursor();
    line.cursor.clearSelection();
    m_editor->setExtraSelections({line});
}

void MainWindow::updatePosition()
{
    m_positionLabel->setVisible(!m_phone && m_mode != Mode::Rendered);
    const QTextCursor cursor = m_editor->textCursor();
    QString text = tr("Line %1, Column %2").arg(cursor.blockNumber() + 1).arg(cursor.positionInBlock() + 1);
    if (cursor.hasSelection())
        text += u' ' + tr("(%n selected)", nullptr, int(cursor.selectionEnd() - cursor.selectionStart()));
    if (m_unreadable)
        text += u' ' + tr("(read-only)");
    m_positionLabel->setText(text);
}

void MainWindow::updateCounts(const QString &text)
{
    int words = 0;
    bool inWord = false;
    for (const QChar c : text) {
        const bool letter = c.isLetterOrNumber();
        if (letter && !inWord)
            ++words;
        inWord = letter;
    }
    m_countLabel->setText(tr("%n words", nullptr, words) + QStringLiteral(", ")
                          + tr("%n characters", nullptr, int(text.size())) + QStringLiteral(", ")
                          + tr("%n lines", nullptr, m_editor->document()->blockCount()));
}

void MainWindow::preferences()
{
    PreferencesDialog dialog(this);
    if (m_phone)
        dialog.fitWindow(this);
    dialog.exec();
}

void MainWindow::copy()
{
    if (m_editor->hasFocus())
        m_editor->copy();
    else
        m_view->copy();
}

void MainWindow::newDocument()
{
    if (maybeSave())
        resetDocument(m_editMode);
}

void MainWindow::closeDocument()
{
    if (maybeSave())
        resetDocument(Mode::Rendered);
}

void MainWindow::resetDocument(Mode mode)
{
    setText(TextFile::Decoded());
    setCurrentFile(QString());
    setMode(mode);  // draws it, if it is seen
}

void MainWindow::open()
{
    if (!maybeSave())
        return;
    const QString dir = m_path.isEmpty() || TextFile::isDocumentUri(m_path) ? QDir::homePath()
                                                                             : QFileInfo(m_path).absolutePath();
    const QString path = QFileDialog::getOpenFileName(this, tr("Open"), dir, markdownFilter());
    if (!path.isEmpty())
        openFile(path);
}

bool MainWindow::save()
{
    // a file that is not UTF-8 is not saved over: it would keep the marks for what was not read
    return m_path.isEmpty() || m_unreadable ? saveAs() : writeFile(m_path);
}

bool MainWindow::saveAs()
{
    // A file that is not UTF-8 gets a name of its own for its UTF-8 copy
    const bool document = TextFile::isDocumentUri(m_path);
    QString suggested = m_path.isEmpty() ? QDir::homePath() + QStringLiteral("/untitled.md")
                        : document       ? QDir::homePath() + u'/' + displayName(m_path)
                                         : m_path;
    if (m_unreadable) {
        const QFileInfo info(suggested);
        suggested = info.path() + u'/' + info.completeBaseName() + QStringLiteral(" (UTF-8).md");
    }
    // the dialog adds the suffix itself, and so asks before replacing the file it names
    QFileDialog dialog(this, tr("Save As"), suggested, markdownFilter());
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("md"));
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return false;
    const QString path = dialog.selectedFiles().constFirst();
    // ...and never over the file it came from: what could not be read would be lost from it
    if (m_unreadable && canonicalPath(path) == m_path) {
        showError(tr("Save As"), tr("%1 is not UTF-8: saved over, what could not be read in it would be lost. "
                                    "Choose another name for the UTF-8 copy.").arg(displayName(m_path)));
        return false;
    }
    return writeFile(path);
}

bool MainWindow::writeFile(const QString &path)
{
    // what could not be read is written as U+FFFD, in UTF-8: a copy, never the file it came from
    TextFile::Format format = m_format;
    if (m_unreadable)
        format = TextFile::Format{QStringConverter::Utf8, false, m_format.crlf};
    const QString text = m_editor->toPlainText();
    const QByteArray data = TextFile::encode(text, format);

    QString error;
    if (!TextFile::write(path, data, &error)) {
        showError(tr("Save"), tr("Cannot save %1:\n%2").arg(nativePath(path), error));
        return false;
    }
    m_diskHash = qHash(data);
    m_format = format;
    if (m_unreadable) {
        m_unreadable = false;
        m_editor->setReadOnly(false);
        updatePosition();
    }
    m_editor->document()->setModified(false);
    const QString canonical = canonicalPath(path);
    if (canonical != m_path) {
        setCurrentFile(canonical);
        addRecentFile(canonical);
        textChanged(text);  // relative pictures and links are now found from here
    }
    statusBar()->showMessage(tr("Saved"), messageMs);
    return true;
}

bool MainWindow::maybeSave()
{
    if (!m_editor->document()->isModified())
        return true;
    const QString name = m_path.isEmpty() ? tr("Untitled") : displayName(m_path);
    QMessageBox box(QMessageBox::Warning, tr("Unsaved Changes"), tr("%1 has changes that are not saved.").arg(name),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);
    const int answer = box.exec();
    if (answer == QMessageBox::Save)
        return save();
    return answer == QMessageBox::Discard;
}

void MainWindow::reload()
{
    if (m_path.isEmpty())
        return;
    if (m_editor->document()->isModified()) {
        QMessageBox box(QMessageBox::Question, tr("Reload"),
                        tr("Reload %1 and lose the changes made here?").arg(displayName(m_path)),
                        QMessageBox::Yes | QMessageBox::No, this);
        box.setTextFormat(Qt::PlainText);
        if (box.exec() != QMessageBox::Yes)
            return;
    }
    QByteArray data;
    QString error;
    if (!TextFile::read(m_path, &data, &error)) {
        showError(tr("Reload"), tr("Cannot open %1:\n%2").arg(nativePath(m_path), error));
        return;
    }
    applyReload(data);
}

void MainWindow::fileChangedOnDisk(const QString &path)
{
    // Editors save by writing a new file and renaming it over the old one; the watcher then
    // follows a file that is gone and has to be told about the new one
    QTimer::singleShot(diskSettleMs, this, [this, path] {
        if (path != m_path)
            return;
        watch(path);
        if (!QFileInfo::exists(path)) {
            statusBar()->showMessage(tr("%1 is no longer there").arg(nativePath(path)));
            return;
        }
        QByteArray data;
        QString error;
        if (!TextFile::read(path, &data, &error)) {
            statusBar()->showMessage(tr("%1 changed on disk, and cannot be read: %2").arg(nativePath(path), error));
            return;
        }
        if (qHash(data) == m_diskHash)
            return;  // as last read or written here: our own save
        if (m_editor->document()->isModified()) {
            statusBar()->showMessage(tr("The file has changed on disk; File > Reload takes it"));
            return;
        }
        applyReload(data);  // what was just read, not read again
        statusBar()->showMessage(tr("Reloaded: the file changed on disk"), messageMs);
    });
}

void MainWindow::watch(const QString &path)
{
    // the file, and its folder for when the file is deleted and made again
    const QStringList watched = m_watcher.files() + m_watcher.directories();
    if (!watched.isEmpty())
        m_watcher.removePaths(watched);
    // an Android document cannot be watched: it is no file on a disk that the program sees
    if (path.isEmpty() || TextFile::isDocumentUri(path))
        return;
    if (QFileInfo::exists(path))
        m_watcher.addPath(path);
    m_watcher.addPath(QFileInfo(path).absolutePath());
}

void MainWindow::setCurrentFile(const QString &path)
{
    m_path = path;
    watch(path);
    updateTitle();
    updateOpenButton();
}

void MainWindow::exportHtml()
{
    const QString path = exportPath(tr("Export HTML"), QStringLiteral("html"), tr("HTML (*.html *.htm)"));
    if (path.isEmpty())
        return;
    // from the source as it is: the view need not be drawn first
    const QByteArray html = m_view->exportHtml(m_editor->toPlainText().toUtf8(), documentUrl());
    QString error;
    if (!TextFile::write(path, html, &error))
        showError(tr("Export HTML"), tr("Cannot write %1:\n%2").arg(nativePath(path), error));
}

void MainWindow::exportPdf()
{
    const QString path = exportPath(tr("Export PDF"), QStringLiteral("pdf"), tr("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool written = writePdf(path, &error);
    QApplication::restoreOverrideCursor();
    if (written)
        statusBar()->showMessage(tr("Exported %1").arg(nativePath(path)), messageMs);
    else
        showError(tr("Export PDF"), tr("Cannot write %1:\n%2").arg(nativePath(path), error));
}

bool MainWindow::writePdf(const QString &path, QString *error)
{
    // laid out for the paper only: the view need not be drawn first
    return PdfExport::write(path, m_view->printDocument(m_editor->toPlainText().toUtf8(), documentUrl()),
                            PdfExport::Options::load(), error);
}

void MainWindow::showFindBar()
{
    m_findBar->show();
    const QString selected = m_mode == Mode::Rendered ? m_view->selectedText()
                                                     : m_editor->textCursor().selectedText();
    if (!selected.isEmpty() && !selected.contains(QChar::ParagraphSeparator))
        m_findEdit->setText(selected);
    m_findEdit->selectAll();
    m_findEdit->setFocus();
}

void MainWindow::find(Direction direction)
{
    const QString text = m_findEdit->text();
    if (text.isEmpty()) {
        showFindBar();
        return;
    }
    const bool backward = direction == Direction::Backward;
    QTextDocument::FindFlags flags;
    if (backward)
        flags |= QTextDocument::FindBackward;

    bool wrapped = false;
    bool found = false;
    // in the source when that is what is shown, or what was used last beside the view
    const bool inSource = m_mode == Mode::Source || (m_mode == Mode::Split && m_editor->hasFocus());
    if (inSource) {
        found = m_editor->find(text, flags);
        if (!found) {
            // round to the other end
            QTextCursor cursor = m_editor->textCursor();
            cursor.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
            m_editor->setTextCursor(cursor);
            found = m_editor->find(text, flags);
            wrapped = found;
        }
    } else {
        const bool incremental = false;
        found = m_view->findText(text, flags, incremental, &wrapped);
    }
    // in the status bar: a word beside the field would push the buttons about
    if (!found)
        statusBar()->showMessage(tr("Not found: %1").arg(text), findMessageMs);
    else if (wrapped)
        statusBar()->showMessage(backward ? tr("Reached the beginning, continued from the end")
                                          : tr("Reached the end, continued from the beginning"), findMessageMs);
    else
        statusBar()->clearMessage();
}

void MainWindow::addRecentFile(const QString &path)
{
    QSettings settings;
    QStringList files = settings.value(QStringLiteral("recentFiles")).toStringList();
    files.removeAll(path);
    files.prepend(path);
    while (files.size() > maxRecentFiles)
        files.removeLast();
    settings.setValue(QStringLiteral("recentFiles"), files);
}

void MainWindow::removeRecentFile(const QString &path)
{
    QSettings settings;
    QStringList files = settings.value(QStringLiteral("recentFiles")).toStringList();
    files.removeAll(path);
    settings.setValue(QStringLiteral("recentFiles"), files);
}

void MainWindow::fillRecentMenu()
{
    // Made as the menu opens, never from one of its own items: an item's action is not deleted
    // while it is still being handled
    m_recentMenu->clear();
    const QStringList files = QSettings().value(QStringLiteral("recentFiles")).toStringList();
    for (const QString &path : files) {
        QAction *action = m_recentMenu->addAction(nativePath(path));
        connect(action, &QAction::triggered, this, [this, path] {
            // one that is gone leaves the list, once told
            if (maybeSave() && !openFile(path))
                removeRecentFile(path);
        });
    }
    if (files.isEmpty()) {
        m_recentMenu->addAction(tr("No Recent Files"))->setEnabled(false);
        return;
    }
    m_recentMenu->addSeparator();
    m_recentMenu->addAction(tr("&Clear List"), this, [this] {
        QSettings().remove(QStringLiteral("recentFiles"));
        refreshStartPage();
    });
}

void MainWindow::updateTitle()
{
    const QString name = m_path.isEmpty() ? tr("Untitled") : displayName(m_path);
    setWindowTitle(name + QStringLiteral("[*] — ") + QApplication::applicationDisplayName());
    setWindowFilePath(m_path);
}

void MainWindow::about()
{
    QMessageBox::about(this, tr("About %1").arg(QApplication::applicationDisplayName()),
                       tr("<h3>%1 %2</h3>"
                          "<p>A Markdown viewer that is an editor when asked.</p>"
                          "<p>Free software under the GNU GPL version 3.</p>"
                          "<p>Built with "
                          "<a href=\"https://github.com/mity/md4c\">md4c</a> (MIT), "
                          "<a href=\"https://github.com/litehtml/litehtml\">litehtml</a> (BSD), "
                          "gumbo (Apache 2.0) and "
                          "<a href=\"https://code.qt.io/cgit/playground/qlitehtml.git\">qlitehtml</a> "
                          "(GPL 3 with the Qt exception).</p>"
                          "<p><a href=\"%3\">github.com/coozoo/qtmdview</a></p>")
                           .arg(QApplication::applicationDisplayName(), QApplication::applicationVersion(),
                                QLatin1String(repositoryUrl))
                       + QStringLiteral("<p><img src=\":/images/flag-ukraine.png\" width=\"24\" height=\"16\"> ")
                       + tr("<a href=\"%1\">Support Ukraine</a> in its fight for independence against the empire.")
                           .arg(QLatin1String(supportUkraineUrl))
                       + QStringLiteral("</p>"));
}

void MainWindow::checkForUpdates(bool asked)
{
    if (ReleaseCheck::currentTag().isEmpty()) {
        if (asked) {
            QMessageBox::information(this, tr("Check for Updates"),
                                     tr("This copy was not built for a release (it is a development build or a "
                                        "distribution's package, which the system updates), so it cannot tell how new "
                                        "it is. The releases are <a href=\"%1\">here</a>.")
                                         .arg(ReleaseCheck::releasesPage().toString()));
        }
        return;
    }
    m_updateAsked = asked;
    QSettings().setValue(QString::fromLatin1(lastCheckKey), QDateTime::currentDateTime());
    m_releaseCheck->check();
}

void MainWindow::showNewRelease()
{
    if (!m_newRelease.isValid())
        return;
    const ReleaseCheck::Release release = m_newRelease;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Version %1").arg(release.version));
    auto *layout = new QVBoxLayout(&dialog);
    QString ourBuild;
    ReleaseCheck::parseTag(ReleaseCheck::currentTag(), nullptr, &ourBuild);
    const auto day = [](const QString &built) {
        return QLocale().toString(QDateTime::fromString(built, QStringLiteral("yyyyMMddHHmm")).date(), QLocale::ShortFormat);
    };
    auto *intro = new QLabel(tr("Version %1 of %2 is out, made on %3. This one is %4, of %5.")
                                 .arg(release.version, QApplication::applicationDisplayName(), day(release.built),
                                      QApplication::applicationVersion(), day(ourBuild)),
                             &dialog);
    intro->setWordWrap(true);
    layout->addWidget(intro);
    auto *notes = new QTextBrowser(&dialog);
    notes->setOpenExternalLinks(true);
    notes->setMarkdown(release.notes.isEmpty() ? tr("No notes came with it.") : release.notes);
    layout->addWidget(notes, 1);
    auto *buttons = new QDialogButtonBox(&dialog);
    // an AppImage and an installed copy replace themselves; the others are pointed to the page
    const bool updates = Updater::assetFor(release) != nullptr;
    if (updates) {
        QPushButton *update = buttons->addButton(tr("Update Now"), QDialogButtonBox::AcceptRole);
        update->setDefault(true);
        connect(update, &QPushButton::clicked, &dialog, [this, &dialog, release] {
            dialog.accept();
            updateTo(release);
        });
    }
    bool downloads = false;
#ifdef Q_OS_ANDROID
    // the APK handed to the browser, which downloads it, and Android installs it over this one
    // from there (every release is signed with the same key), as trackrideviz does
    if (const ReleaseCheck::Asset *apk = release.assetEndingWith(QStringLiteral(".apk"))) {
        downloads = true;
        QPushButton *download = buttons->addButton(tr("Download the Update"), QDialogButtonBox::AcceptRole);
        download->setDefault(true);
        connect(download, &QPushButton::clicked, &dialog, [&dialog, url = apk->url] {
            QDesktopServices::openUrl(url);
            dialog.accept();
        });
    }
#endif
    QPushButton *page = buttons->addButton(tr("Open the Release Page"), QDialogButtonBox::AcceptRole);
    page->setDefault(!updates && !downloads);
    QPushButton *skip = buttons->addButton(tr("Skip This Version"), QDialogButtonBox::DestructiveRole);
    buttons->addButton(tr("Later"), QDialogButtonBox::RejectRole);
    connect(page, &QPushButton::clicked, &dialog, [&dialog, release] {
        QDesktopServices::openUrl(release.page.isValid() ? release.page : ReleaseCheck::releasesPage());
        dialog.accept();
    });
    connect(skip, &QPushButton::clicked, &dialog, [this, &dialog, release] {
        // not shown again until a newer one comes
        QSettings().setValue(QString::fromLatin1(skippedReleaseKey), release.tag);
        m_updateLabel->hide();
        m_updateAction->setVisible(false);
        dialog.reject();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (m_phone) {
        // the buttons one over another: side by side they went past the screen's edge
        buttons->setOrientation(Qt::Vertical);
        QScroller::grabGesture(notes->viewport(), QScroller::LeftMouseButtonGesture);
        fitPhoneWindow(&dialog, this);
    } else {
        dialog.resize(releaseNotesSize);
    }
    dialog.exec();
}

void MainWindow::updateTo(const ReleaseCheck::Release &release)
{
    const Updater::Next next = Updater::prepare(this, release);
    if (!next.isValid())
        return;
    if (Updater::kind() == Updater::Kind::AppImage) {
        m_updateLabel->hide();
        m_updateAction->setVisible(false);
        if (QMessageBox::question(this, tr("Update"), tr("Version %1 is in place. Restart now to use it?").arg(release.version))
            != QMessageBox::Yes) {
            statusBar()->showMessage(tr("Version %1 starts the next time the program does.").arg(release.version),
                                     longMessageMs);
            return;
        }
    }
    // the installer waits for the program to end; unsaved changes are asked about first, and the
    // window stays if the new version does not start
    if (!maybeSave())
        return;
    if (!QProcess::startDetached(next.program, next.arguments)) {
        showError(tr("Update"), tr("Could not start %1. Start it by hand, or take the new version from the release page.")
                                    .arg(QDir::toNativeSeparators(next.program)));
        return;
    }
    // saved or let go already: not asked about again as the windows close
    m_editor->document()->setModified(false);
    QApplication::closeAllWindows();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!maybeSave()) {
        event->ignore();
        return;
    }
    saveSettings();
    event->accept();
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    // drawn now that it has its size (a file from the command line is opened before)
    renderViewIfStale();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile())
            paths.append(url.toLocalFile());
    }
    event->acceptProposedAction();
    // opened once the drop is over: a question asked (unsaved changes) or an error shown during it
    // would keep the file manager waiting for its answer
    QTimer::singleShot(0, this, [this, paths] {
        bool first = true;
        for (const QString &path : paths) {
            // the first in this window, if it may be replaced; the others in windows of their own
            if (first && maybeSave()) {
                openFile(path);
            } else {
                auto *window = new MainWindow;
                window->show();
                if (!window->openFile(path))
                    window->deleteLater();  // not close(): that would keep its size as the one to open with
            }
            first = false;
        }
    });
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    // once after a change of style, which sends several; the colours of a hidden source are
    // made when it is shown (the highlighter is not attached then)
    if (event->type() == QEvent::PaletteChange && !m_recolourQueued) {
        m_recolourQueued = true;
        QTimer::singleShot(0, this, [this] {
            m_recolourQueued = false;
            m_highlighter->updateFormats(palette());
            highlightCurrentLine();
            updatePhoneIcons();
        });
    }
}

bool MainWindow::phoneLayout()
{
    return phoneAsked;
}

void MainWindow::setPhoneLayout(bool phone)
{
    phoneAsked = phone;
}

void MainWindow::setupPhoneLayout()
{
    // the menus behind a button of the bar; their shortcuts kept for a keyboard plugged in
    menuBar()->hide();
    m_mainBar->hide();
    const std::function<void(const QList<QAction *> &)> keepShortcuts = [&](const QList<QAction *> &actions) {
        for (QAction *action : actions) {
            if (action->menu())
                keepShortcuts(action->menu()->actions());
            else if (!action->shortcut().isEmpty())
                addAction(action);
        }
    };
    keepShortcuts(menuBar()->actions());
    qApp->installEventFilter(new BackClosesDialogs(this));
    m_editMode = Mode::Source;  // the source alone, as the swipe brings it; Split is a tap away
    // a finger scrolls the page itself; a scroll bar beside it costs each step
    m_view->setScrollIndicator();
    m_editor->setScrollIndicator();
    setContextMenuPolicy(Qt::NoContextMenu);  // no list of bars to hide

    // a line for a message while there is one, rather than the position and the counts
    statusBar()->hide();
    m_countLabel->hide();
    connect(statusBar(), &QStatusBar::messageChanged, this,
            [this](const QString &message) { statusBar()->setVisible(!message.isEmpty()); });

    // the contents come down over the document, and go when a heading is chosen
    m_contentsDock->setWidget(nullptr);
    m_contentsDock->hide();
    m_contentsPanel = new ContentsPanel(m_contents, centralWidget());
    m_contents->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_contents->setStyleSheet(QStringLiteral("QTreeView::item { padding: 8px 0; }"));  // a finger's size
    QScroller::grabGesture(m_contents->viewport(), QScroller::LeftMouseButtonGesture);
    // the files opened lately, on the empty page, the same
    m_recentList->setStyleSheet(QStringLiteral("QListWidget::item { padding: 10px 2px; border-bottom: 1px solid palette(mid); }"));
    QScroller::grabGesture(m_recentList->viewport(), QScroller::LeftMouseButtonGesture);
    connect(m_contents, &ContentsView::headingActivated, m_contentsPanel, &ContentsPanel::close);
    auto *contentsAction = new QAction(tr("&Contents"), this);
    contentsAction->setCheckable(true);
    contentsAction->setShortcut(m_contentsAction->shortcut());
    contentsAction->setToolTip(tr("The headings, over the document"));
    m_viewMenu->insertAction(m_contentsAction, contentsAction);
    m_viewMenu->removeAction(m_contentsAction);
    removeAction(m_contentsAction);
    addAction(contentsAction);
    m_contentsAction = contentsAction;
    connect(contentsAction, &QAction::triggered, this,
            [this](bool open) { open ? m_contentsPanel->open() : m_contentsPanel->close(); });
    connect(m_contentsPanel, &ContentsPanel::openChanged, this, [this](bool open) {
        m_contentsAction->setChecked(open);
        if (open) {
            updateContentsPosition();
            // the marked heading in sight, also when it is the same as when the list was flicked away
            if (QTreeWidgetItem *current = m_contents->currentItem())
                m_contents->scrollToItem(current);
        }
    });

    m_phoneBar = new QToolBar(tr("Document"), this);
    m_phoneBar->setObjectName(QStringLiteral("phoneToolBar"));
    m_phoneBar->setMovable(false);
    m_phoneBar->setFloatable(false);
    m_phoneBar->addAction(m_contentsAction);
    for (QAction *action : {m_renderedAction, m_splitAction, m_sourceAction}) {
        m_phoneBar->addAction(action);
        if (auto *button = qobject_cast<QToolButton *>(m_phoneBar->widgetForAction(action)))
            button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    }
    auto *spacer = new QWidget(m_phoneBar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_phoneBar->addWidget(spacer);
    m_phoneBar->addAction(m_openAction);
    m_phoneBar->addAction(m_findAction);
    auto *more = new QMenu(this);
    more->addActions(menuBar()->actions());
    more->addAction(m_updateAction);  // seen at once while there is a newer version
    m_moreAction = new QAction(tr("More"), this);
    m_moreAction->setMenu(more);
    m_phoneBar->addAction(m_moreAction);
    if (auto *button = qobject_cast<QToolButton *>(m_phoneBar->widgetForAction(m_moreAction))) {
        button->setPopupMode(QToolButton::InstantPopup);
        button->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
    }
    updatePhoneIcons();
    addToolBar(Qt::TopToolBarArea, m_phoneBar);
    m_phoneBar->installEventFilter(this);
    for (QWidget *child : m_phoneBar->findChildren<QWidget *>())
        child->installEventFilter(this);

    // scrolled by a finger, sideways only within a code block; the scroll bars only show where
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_viewGestures->setEnabled(true);
    m_editorGestures->setEnabled(true);
    // the source has Android's own selection, with its handles and menu
    m_editorGestures->setHoldSelects(false);

    // no menu to copy the view's selection from: a button for it, at the top while there is one
    m_copyButton = new QPushButton(tr("Copy"), m_view);
    m_copyButton->setStyleSheet(QStringLiteral("QPushButton { padding: 10px 24px; }"));
    m_copyButton->hide();
    connect(m_copyButton, &QPushButton::clicked, this, [this] {
        m_view->copy();
        m_copyButton->hide();
        statusBar()->showMessage(tr("Copied"), messageMs);
    });
    connect(m_view, &DocumentView::selectionMade, this, [this] {
        m_copyButton->adjustSize();
        m_copyButton->move((m_view->width() - m_copyButton->width()) / 2, m_view->viewport()->y() + 8);
        m_copyButton->show();
        m_copyButton->raise();
    });
    // (an ordinary widget over the page: while shown, each step of a scroll copies the window)
    connect(m_view, &DocumentView::clicked, m_copyButton, &QWidget::hide);
    connect(m_view->verticalScrollBar(), &QScrollBar::valueChanged, m_copyButton, &QWidget::hide);
}

void MainWindow::placePhoneBar()
{
    if (!m_phoneBar)
        return;
    const bool wide = phoneWide();
    const Qt::ToolBarArea area = wide ? Qt::LeftToolBarArea : Qt::TopToolBarArea;
    if (toolBarArea(m_phoneBar) != area)
        addToolBar(area, m_phoneBar);
    // Split side by side when turned, upright the source above the document
    m_splitter->setOrientation(wide ? Qt::Horizontal : Qt::Vertical);
}

void MainWindow::updatePhoneIcons()
{
    if (!m_phoneBar)
        return;
    const QColor color = palette().color(QPalette::ButtonText);
    m_contentsAction->setIcon(barIcon(BarIcon::Contents, color));
    m_openAction->setIcon(barIcon(BarIcon::Open, color));
    m_findAction->setIcon(barIcon(BarIcon::Find, color));
    m_moreAction->setIcon(barIcon(BarIcon::More, color));
}

void MainWindow::showOnPhone(Mode mode)
{
    if (mode == m_mode)
        return;
    if (mode == Mode::Source) {
        // the source alone, also from Split or after it (which goToSource would bring back)
        m_editMode = Mode::Source;
        if (m_mode == Mode::Split)
            setMode(Mode::Source);
        else
            goToSource(ViewPlace::Top);
        return;
    }
    // the view at the source's top line, once drawn (it may have changed while hidden)
    const double line = editorTopLine();
    setMode(Mode::Rendered);
    QTimer::singleShot(0, this, [this, line] { m_view->verticalScrollBar()->setValue(m_view->lineY(line)); });
}

bool MainWindow::contentsShown() const
{
    return m_contentsPanel ? m_contentsPanel->isOpen() : m_contentsDock->isVisible();
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    placePhoneBar();
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
    // Android's Back: what is over the document goes first, then the source; at the document it
    // leaves the program, as Back does
    if (event->key() == Qt::Key_Back) {
        if (m_contentsPanel && m_contentsPanel->isOpen()) {
            m_contentsPanel->close();
            return;
        }
        if (m_findBar->isVisible()) {
            m_findBar->hide();
            return;
        }
        if (m_phone && m_mode != Mode::Rendered) {
            showOnPhone(Mode::Rendered);
            return;
        }
    }
    QMainWindow::keyPressEvent(event);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // a pull from the phone's bar into the page (down from the top, sideways from the side)
    // brings the contents down
    const QEvent::Type type = event->type();
    if (watched == m_view && type == QEvent::Resize)
        placeStartPage();
    if (watched == m_phoneBar && type == QEvent::ChildAdded) {  // a button made later pulls too
        if (auto *child = qobject_cast<QWidget *>(static_cast<QChildEvent *>(event)->child()))
            child->installEventFilter(this);
    }
    auto *widget = type == QEvent::MouseButtonPress || type == QEvent::MouseMove ? qobject_cast<QWidget *>(watched) : nullptr;
    if (m_phoneBar && widget && (widget == m_phoneBar || m_phoneBar->isAncestorOf(widget))) {
        if (type == QEvent::MouseButtonPress) {
            m_barPressPos = static_cast<QMouseEvent *>(event)->globalPosition().toPoint();
            m_barPulled = false;
        } else if (type == QEvent::MouseMove && !m_barPulled
                   && (static_cast<QMouseEvent *>(event)->buttons() & Qt::LeftButton)) {
            const QPoint moved = static_cast<QMouseEvent *>(event)->globalPosition().toPoint() - m_barPressPos;
            const bool side = m_phoneBar->orientation() == Qt::Vertical;
            const int away = side ? moved.x() : moved.y();
            const int along = side ? moved.y() : moved.x();
            if (away > barPullDistances * QGuiApplication::styleHints()->startDragDistance() && away > std::abs(along)) {
                m_barPulled = true;
                m_contentsPanel->open();
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}
