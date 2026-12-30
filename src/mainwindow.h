#pragma once

#include "textfile.h"

#include <QFileSystemWatcher>
#include <QMainWindow>
#include <QTimer>

class ContentsView;
class DocumentView;
class MarkdownHighlighter;
class SourceEditor;
class QAction;
class QActionGroup;
class QDockWidget;
class QLabel;
class QLineEdit;
class QMenu;
class QSplitter;

// One document in a window: the rendered view, its source, or both side by side.
// A file opens rendered, to be read; Ctrl+E goes to the source to change it, and back.
class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    enum class Mode { Rendered, Split, Source };
    Q_ENUM(Mode)

    explicit MainWindow(QWidget *parent = nullptr);

    // The file in this window, with whatever it needs telling (it cannot be read, it is not
    // UTF-8), into Open Recent; the place in it, if given, is an id in the document (a heading's)
    bool openFile(const QString &path, const QString &fragment = QString());
    // The same without a word to anyone and without Open Recent, for the command line; false,
    // and why, if it cannot be read
    bool loadFile(const QString &path, QString *error);
    void setMode(Mode mode);
    Mode mode() const { return m_mode; }
    // the file is not UTF-8: shown with U+FFFD for what could not be read
    bool isUnreadable() const { return m_unreadable; }
    // the document as a PDF, with the options of Preferences; false, and a message, if it fails
    bool writePdf(const QString &path, QString *error);

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    enum class Direction { Forward, Backward };
    // where in the view the source is to go: the block the mouse was pressed in, or the top
    enum class ViewPlace { Pressed, Top };

    static QString markdownFilter();

    void createActions();
    void createFindBar();
    void loadSettings();
    void saveSettings() const;

    void newDocument();
    void closeDocument();
    // an empty, untitled document in this mode
    void resetDocument(Mode mode);
    void setText(const TextFile::Decoded &decoded);
    // the lines' ends the file is saved with: CR LF (Windows) or LF (Linux, the default)
    void setCrlf(bool crlf);
    // the file's bytes as read anew (Reload, a change on disk), the place in both kept
    void applyReload(const QByteArray &data);
    void showError(const QString &title, const QString &text);
    // a path to export to, beside the file, with this suffix; empty if none was chosen
    QString exportPath(const QString &title, const QString &suffix, const QString &filter);
    void warnUnreadable();
    void open();
    bool save();
    bool saveAs();
    bool writeFile(const QString &path);
    bool maybeSave();
    void reload();
    void fileChangedOnDisk(const QString &path);
    void setCurrentFile(const QString &path);
    void watch(const QString &path);
    void exportHtml();
    void exportPdf();

    // after a pause in typing: the counts, and the view if it is shown
    void editPaused();
    // The text changed: the view drawn from it if it is seen, or marked stale to be drawn when it
    // is (the contents then get the headings from the parser, with no drawing)
    void textChanged(const QString &text);
    bool viewShown() const;
    void renderViewIfStale();
    void renderView(const QString &text);
    void updateHeadings(const QString &text);
    // where relative links and pictures are found: beside the file, or in the current folder
    QUrl documentUrl() const;
    void toggleEditing();
    void showFindBar();
    void find(Direction direction);
    void syncViewToEditor();
    // The source to the place in the view, lined up with the view, which stays where it is
    void showViewInSource(ViewPlace place);
    void goToSource(ViewPlace place);
    double editorTopLine() const;
    void setEditorTopLine(double line);
    void copy();

    void goToHeading(const QString &id, int line);
    void updateContentsPosition();
    void highlightCurrentLine();
    void updatePosition();
    void updateCounts(const QString &text);
    void preferences();

    void addRecentFile(const QString &path);
    void removeRecentFile(const QString &path);
    void fillRecentMenu();
    void updateTitle();
    void about();

    QSplitter *m_splitter = nullptr;
    SourceEditor *m_editor = nullptr;
    DocumentView *m_view = nullptr;
    MarkdownHighlighter *m_highlighter = nullptr;

    ContentsView *m_contents = nullptr;
    QDockWidget *m_contentsDock = nullptr;
    QLabel *m_positionLabel = nullptr;
    QLabel *m_countLabel = nullptr;

    QWidget *m_findBar = nullptr;
    QLineEdit *m_findEdit = nullptr;

    QMenu *m_recentMenu = nullptr;
    QAction *m_renderedAction = nullptr;
    QAction *m_splitAction = nullptr;
    QAction *m_sourceAction = nullptr;
    QActionGroup *m_modeGroup = nullptr;
    QActionGroup *m_rawHtmlGroup = nullptr;
    QAction *m_limitWidthAction = nullptr;
    QAction *m_lineNumbersAction = nullptr;
    QAction *m_openRenderedAction = nullptr;
    QActionGroup *m_lineEndGroup = nullptr;
    QAction *m_lfAction = nullptr;
    QAction *m_crlfAction = nullptr;

    QString m_path;
    TextFile::Format m_format;  // how the file is written: its encoding as read, LF unless chosen
    bool m_fileHadCrlf = false;  // the file as read had CR LF
    bool m_unreadable = false;  // not UTF-8: shown, but not to be saved over (see openFile)
    size_t m_diskHash = 0;      // of the bytes last read or written: a change on disk that is ours
    Mode m_mode = Mode::Rendered;
    Mode m_editMode = Mode::Split;  // where Ctrl+E goes from the rendered view
    bool m_editorFollowsView = false;  // the source is being moved to the view: the view stays
    bool m_viewStale = false;  // the source changed since the view was drawn
    bool m_recolourQueued = false;  // a palette change waits for the others that come with it
    QString m_pendingFragment;  // a heading to go to once the view is drawn
    QTimer m_editTimer;
    QFileSystemWatcher m_watcher;
};
