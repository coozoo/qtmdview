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
#include <QJniObject>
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
// The file Android asks the program to show (Open with, from a file manager), taken once: the
// activity keeps its intent and gives it again each time the program comes back on screen
QString takeViewedFile()
{
    const QJniObject activity = QNativeInterface::QAndroidApplication::context();
    QJniObject intent = activity.callObjectMethod("getIntent", "()Landroid/content/Intent;");
    if (!intent.isValid())
        return QString();
    if (intent.callObjectMethod("getAction", "()Ljava/lang/String;").toString() != QStringLiteral("android.intent.action.VIEW"))
        return QString();
    const QString uri = intent.callObjectMethod("getDataString", "()Ljava/lang/String;").toString();
    intent.callObjectMethod("setAction", "(Ljava/lang/String;)Landroid/content/Intent;",
                            QJniObject::fromString(QStringLiteral("android.intent.action.MAIN")).object<jstring>());
    // a content:// document as it is (Qt reads those); a file:// one as its path
    const QUrl url(uri);
    return url.isLocalFile() ? url.toLocalFile() : uri;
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
    // No command line on Android: a file comes in the activity's intent, also while the program
    // runs (QtActivity's subclass in android/src keeps the newest one)
    const auto openViewed = [last] {
        const QString file = takeViewedFile();
        if (!file.isEmpty())
            last->openFromSystem(file);
    };
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, last, [openViewed](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive)
            openViewed();
    });
    QTimer::singleShot(0, last, openViewed);
#endif
    return app.exec();
}
