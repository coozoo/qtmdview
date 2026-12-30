/* Author: Yuriy Kuzin
 */
#include "appearance.h"
#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QIcon>

#include <cstdio>

const QString APP_VERSION = "0.01";

namespace {

// to stderr itself: where Qt is built for journald (Fedora), qCritical() goes to the journal
// whenever stderr is not a terminal, and a script would never see why it failed
void printError(const QString &message)
{
    std::fprintf(stderr, "%s\n", qUtf8Printable(message));
}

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
    parser.addOption(split);
    parser.addOption(source);
    parser.addOption(pdf);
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

    const MainWindow::Mode mode = parser.isSet(source) ? MainWindow::Mode::Source
                                : parser.isSet(split)  ? MainWindow::Mode::Split
                                                       : MainWindow::Mode::Rendered;
    const bool modeGiven = parser.isSet(source) || parser.isSet(split);

    int windows = 0;
    for (const QString &path : parser.positionalArguments()) {
        auto *window = new MainWindow;
        if (!window->openFile(QFileInfo(path).absoluteFilePath())) {
            delete window;
            continue;
        }
        if (modeGiven)
            window->setMode(mode);
        window->show();
        ++windows;
    }
    if (windows == 0) {
        auto *window = new MainWindow;
        if (modeGiven)
            window->setMode(mode);
        window->show();
    }
    return app.exec();
}
