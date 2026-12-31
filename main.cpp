/* Author: Yuriy Kuzin
 */
#include "appearance.h"
#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QTimer>
#include <QUrl>
#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#include <QPointer>
#include <QStandardPaths>
#endif

#include <cstdio>

const QString APP_VERSION = "0.01";

namespace {

// to stderr itself: where Qt is built for journald (Fedora), qCritical() goes to the journal
// whenever stderr is not a terminal, and a script would never see why it failed
void printError(const QString &message)
{
    std::fprintf(stderr, "%s\n", qUtf8Printable(message));
}

#ifdef Q_OS_ANDROID
// The file Android asks the program to show or edit (Open with, from a file manager), taken
// once: the activity keeps its intent and gives it again each time the program is on screen
QString takeViewedFile()
{
    const QJniObject activity = QNativeInterface::QAndroidApplication::context();
    QJniObject intent = activity.callObjectMethod("getIntent", "()Landroid/content/Intent;");
    if (!intent.isValid())
        return QString();
    const QString action = intent.callObjectMethod("getAction", "()Ljava/lang/String;").toString();
    if (action != QStringLiteral("android.intent.action.VIEW") && action != QStringLiteral("android.intent.action.EDIT"))
        return QString();
    const QString uri = intent.callObjectMethod("getDataString", "()Ljava/lang/String;").toString();
    intent.callObjectMethod("setAction", "(Ljava/lang/String;)Landroid/content/Intent;",
                            QJniObject::fromString(QStringLiteral("android.intent.action.MAIN")).object<jstring>());
    // A content:// document as it is (Qt reads those through its provider); a file:// one as its
    // path, but never one of the program's own: any app may send it any address
    const QUrl url(uri);
    if (url.scheme() == QStringLiteral("content"))
        return uri;
    if (!url.isLocalFile())
        return QString();
    const QString path = QFileInfo(url.toLocalFile()).canonicalFilePath();
    const QString own = QFileInfo(QFileInfo(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).absolutePath())
                            .canonicalFilePath();
    return path.isEmpty() || own.isEmpty() || path.startsWith(own + u'/') ? QString() : path;
}

QPointer<MainWindow> viewingWindow;

// The files Android gave, one at a time into the window: Save or Discard, asked about the one in
// it, lets events in, among them another file, which the loop then takes, the newest last
void openViewedFiles()
{
    static bool busy = false;
    if (busy || !viewingWindow)
        return;
    busy = true;
    for (QString file = takeViewedFile(); !file.isEmpty() && viewingWindow; file = takeViewedFile())
        viewingWindow->openFromSystem(file);
    busy = false;
}

// MdViewActivity.intentChanged(), from Android's thread when a file is opened while the program
// runs (in split screen it never leaves the screen to come back to it): opened on the program's
void JNICALL intentChanged(JNIEnv *, jclass)
{
    QMetaObject::invokeMethod(qApp, [] { openViewedFiles(); }, Qt::QueuedConnection);
}
#endif

} // namespace

int main(int argc, char *argv[])
{
    // --pdf draws on paper only: no display needed (over ssh, on a server), unless one is asked for
    for (int i = 1; i < argc; ++i) {
        const QByteArray arg(argv[i]);
        if ((arg == "--pdf" || arg.startsWith("--pdf=")) && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
            qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("qtmdview"));
    QApplication::setApplicationDisplayName(QStringLiteral("Qt Markdown View"));
    QApplication::setOrganizationName(QStringLiteral("coozoo"));
    QApplication::setApplicationVersion(APP_VERSION);
    QApplication::setDesktopFileName(QStringLiteral("qtmdview"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/images/qtmdview.png")));
    // the settings are known from here: the language first, the look before any window
    Appearance::loadTranslations();
    Appearance::apply();

    QCommandLineParser parser;
    parser.setApplicationDescription(QCoreApplication::translate("main", "A Markdown viewer that is an editor when asked."));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption split(QStringLiteral("split"),
                                   QCoreApplication::translate("main", "Open with the source beside the document."));
    const QCommandLineOption source(QStringLiteral("source"), QCoreApplication::translate("main", "Open with the source alone."));
    const QCommandLineOption pdf(QStringLiteral("pdf"),
                                 QCoreApplication::translate("main", "Write the file given as a PDF, and quit."),
                                 QCoreApplication::translate("main", "pdf file"));
    const QCommandLineOption phone(QStringLiteral("phone"),
                                   QCoreApplication::translate("main", "A phone's layout, as on Android: the document or the source, swiped from one to the other."));
    parser.addOption(split);
    parser.addOption(source);
    parser.addOption(pdf);
    parser.addOption(phone);
    parser.addPositionalArgument(QStringLiteral("files"),
                                 QCoreApplication::translate("main", "Markdown files to open, each in a window."),
                                 QCoreApplication::translate("main", "[files...]"));
    parser.process(app);

    if (parser.isSet(pdf)) {
        if (parser.positionalArguments().size() != 1) {
            printError(QCoreApplication::translate("main", "--pdf takes one Markdown file."));
            return 2;
        }
        // no dialog to wait for and nothing left in Open Recent: errors go to stderr
        const QString input = QFileInfo(parser.positionalArguments().constFirst()).absoluteFilePath();
        const QString output = parser.value(pdf);
        // --pdf doc.md doc.md would put the PDF in place of the text
        if (QFileInfo::exists(output) && QFileInfo(output).canonicalFilePath() == QFileInfo(input).canonicalFilePath()) {
            printError(QCoreApplication::translate("main", "The PDF would replace %1.").arg(QDir::toNativeSeparators(input)));
            return 2;
        }
        MainWindow window;
        QString error;
        if (!window.loadFile(input, &error)) {
            printError(QCoreApplication::translate("main", "Cannot open %1: %2").arg(QDir::toNativeSeparators(input), error));
            return 1;
        }
        if (window.isUnreadable()) {
            printError(QCoreApplication::translate("main", "%1 is not UTF-8 text: what could not be read is shown as \uFFFD.")
                           .arg(QDir::toNativeSeparators(input)));
        }
        if (!window.writePdf(output, &error)) {
            printError(QCoreApplication::translate("main", "Cannot write %1: %2").arg(QDir::toNativeSeparators(output), error));
            return 1;
        }
        return 0;
    }

    if (parser.isSet(phone))
        MainWindow::setPhoneLayout(true);
    const MainWindow::Mode mode = parser.isSet(source) ? MainWindow::Mode::Source
                                : parser.isSet(split)  ? MainWindow::Mode::Split
                                                       : MainWindow::Mode::Rendered;
    const bool modeGiven = parser.isSet(source) || parser.isSet(split);

    MainWindow *last = nullptr;
    for (const QString &path : parser.positionalArguments()) {
        auto *window = new MainWindow;
        if (!window->openFile(QFileInfo(path).absoluteFilePath())) {
            delete window;
            continue;
        }
        if (modeGiven)
            window->setMode(mode);
        window->show();
        last = window;
    }
    if (!last) {
        last = new MainWindow;
        if (modeGiven)
            last->setMode(mode);
        last->show();
    }
#ifdef Q_OS_ANDROID
    // No command line on Android: a file comes in the activity's intent, at the start, and while
    // the program runs (MdViewActivity keeps the newest and says so; coming back on screen reads
    // it too)
    viewingWindow = last;
    const JNINativeMethod methods[] = {{"intentChanged", "()V", reinterpret_cast<void *>(intentChanged)}};
    QJniEnvironment().registerNativeMethods("io/github/coozoo/qtmdview/MdViewActivity", methods, 1);
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, last, [](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive)
            openViewedFiles();
    });
    QTimer::singleShot(0, last, [] { openViewedFiles(); });
#endif
    return app.exec();
}
