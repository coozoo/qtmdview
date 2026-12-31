#include "updater.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressDialog>
#include <QSettings>
#include <QWidget>

#include <cstdio>

namespace {

const char appImageEnding[] = "-x86_64.AppImage";
const char installerEnding[] = "_WIN64_setup.exe";
const int downloadTimeoutMs = 60000;  // nothing coming for this long ends the download
const int progressSteps = 1000;

#ifdef Q_OS_WIN
// where the installer notes itself (windows/qtmdview.nsi), by whom it was installed
const char uninstallKey[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\qtmdview";

// The installer's note about this copy, when it is the one installed here: "CurrentUser" or
// "AllUsers"; empty when the program came some other way (the zip)
QString installMode()
{
    const QString here = QDir::cleanPath(QCoreApplication::applicationDirPath());
    for (const char *root : {"HKEY_CURRENT_USER", "HKEY_LOCAL_MACHINE"}) {
        const QSettings entry(QStringLiteral("%1\\%2").arg(QLatin1String(root), QLatin1String(uninstallKey)),
                              QSettings::Registry64Format);
        const QString location =
            QDir::cleanPath(QDir::fromNativeSeparators(entry.value(QStringLiteral("InstallLocation")).toString()));
        if (!location.isEmpty() && location.compare(here, Qt::CaseInsensitive) == 0)
            return entry.value(QStringLiteral("InstallMode")).toString();
    }
    return QString();
}
#endif

} // namespace

Updater::Kind Updater::kind()
{
#if defined(Q_OS_WIN)
    return installMode().isEmpty() ? Kind::Other : Kind::WindowsInstaller;
#elif defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    // the AppImage runtime tells where the file it runs from is
    return qEnvironmentVariableIsEmpty("APPIMAGE") ? Kind::Other : Kind::AppImage;
#else
    return Kind::Other;
#endif
}

const ReleaseCheck::Asset *Updater::assetFor(const ReleaseCheck::Release &release)
{
    switch (kind()) {
    case Kind::AppImage:
        return release.assetEndingWith(QString::fromLatin1(appImageEnding));
    case Kind::WindowsInstaller:
        return release.assetEndingWith(QString::fromLatin1(installerEnding));
    case Kind::Other:
        break;
    }
    return nullptr;
}

Updater::Next Updater::prepare(QWidget *parent, const ReleaseCheck::Release &release)
{
    const ReleaseCheck::Asset *asset = assetFor(release);
    if (!asset)
        return Next();
    const QString title = QCoreApplication::translate("Updater", "Update");
    const auto fail = [parent, title](const QString &why) {
        QMessageBox box(QMessageBox::Warning, title, why, QMessageBox::Ok, parent);
        box.setTextFormat(Qt::PlainText);
        box.exec();
        return Next();
    };

    // the AppImage beside the one running (renamed over it at the end: the same disk), the
    // installer among the temporary files
    QString target;
    QString download;
    if (kind() == Kind::AppImage) {
        target = qEnvironmentVariable("APPIMAGE");
        const QFileInfo current(target);
        if (!QFileInfo(current.absolutePath()).isWritable()) {
            return fail(QCoreApplication::translate("Updater", "%1 cannot be changed here. Download the new version from the release page instead.")
                            .arg(current.absolutePath()));
        }
        download = current.absolutePath() + QStringLiteral("/.") + current.fileName() + QStringLiteral(".update");
    } else {
        download = QDir::temp().filePath(asset->name);
        target = download;
    }

    QFile file(download);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return fail(QCoreApplication::translate("Updater", "Could not write %1: %2").arg(QDir::toNativeSeparators(download), file.errorString()));
    QNetworkAccessManager network;
    QNetworkRequest request(asset->url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("qtmdview"));
    // GitHub hands the file over from elsewhere
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(downloadTimeoutMs);
    QNetworkReply *reply = network.get(request);
    QCryptographicHash sha256(QCryptographicHash::Sha256);
    bool written = true;
    QProgressDialog progress(QCoreApplication::translate("Updater", "Downloading %1...").arg(asset->name), QCoreApplication::translate("Updater", "Stop"), 0, progressSteps, parent);
    progress.setWindowTitle(title);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    const auto take = [&](const QByteArray &chunk) {
        sha256.addData(chunk);
        written = written && file.write(chunk) == chunk.size();
    };
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [&] { take(reply->readAll()); });
    QObject::connect(reply, &QNetworkReply::downloadProgress, &progress, [&](qint64 received, qint64 total) {
        const qint64 size = total > 0 ? total : asset->size;
        progress.setValue(size > 0 ? int(progressSteps * received / size) : 0);
    });
    // Qt 6.2 ends a stalled download with the same error as Stop: told apart by who stopped it
    bool stoppedByHand = false;
    QObject::connect(&progress, &QProgressDialog::canceled, reply, [&] {
        stoppedByHand = true;
        reply->abort();
    });
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    take(reply->readAll());
    file.close();
    progress.reset();
    const bool stopped = stoppedByHand && reply->error() == QNetworkReply::OperationCanceledError;
    const QString error = reply->error() == QNetworkReply::NoError ? QString()
                          : reply->error() == QNetworkReply::OperationCanceledError ? QCoreApplication::translate("Updater", "nothing came for a minute")
                                                                                     : reply->errorString();
    reply->deleteLater();
    if (stopped || !error.isEmpty() || !written || file.error() != QFileDevice::NoError) {
        QFile::remove(download);
        if (stopped)
            return Next();
        return fail(QCoreApplication::translate("Updater", "The download failed: %1").arg(error.isEmpty() ? file.errorString() : error));
    }
    // the same file as the one GitHub knows, whole
    const QByteArray sum = sha256.result().toHex();
    if ((!asset->sha256.isEmpty() && sum != asset->sha256) || (asset->size > 0 && QFileInfo(download).size() != asset->size)) {
        QFile::remove(download);
        return fail(QCoreApplication::translate("Updater", "The downloaded file is not the one released (its checksum differs), so it was thrown away. "
                       "Try again later, or take it from the release page."));
    }

    Next next;
    next.program = target;
    if (kind() == Kind::AppImage) {
        QFile::setPermissions(download, QFile::permissions(target) | QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther);
        // in one step: the old file stays whole for the program still running from it
        if (std::rename(QFile::encodeName(download).constData(), QFile::encodeName(target).constData()) != 0) {
            QFile::remove(download);
            return fail(QCoreApplication::translate("Updater", "Could not put the new version in place of %1.").arg(target));
        }
        return next;
    }
#ifdef Q_OS_WIN
    // installed for the user alone: quietly, and the new version started at the end; for everyone
    // Windows asks for an administrator anyway, so the installer shows its pages
    if (installMode() == QLatin1String("CurrentUser"))
        next.arguments = QStringList{QStringLiteral("/S"), QStringLiteral("/CurrentUser"), QStringLiteral("/RESTART")};
    else
        next.arguments = QStringList{QStringLiteral("/AllUsers")};
#endif
    return next;
}
