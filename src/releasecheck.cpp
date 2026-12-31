#include "releasecheck.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

namespace {

const char latestUrl[] = "https://api.github.com/repos/coozoo/qtmdview/releases/latest";
const char releasesUrl[] = "https://github.com/coozoo/qtmdview/releases";
const int timeoutMs = 15000;
const qint64 maxAnswer = 1024 * 1024;  // one release's description and file list, at most

} // namespace

const ReleaseCheck::Asset *ReleaseCheck::Release::assetEndingWith(const QString &ending) const
{
    for (const Asset &asset : assets) {
        if (asset.name.endsWith(ending, Qt::CaseInsensitive))
            return &asset;
    }
    return nullptr;
}

ReleaseCheck::ReleaseCheck(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

QString ReleaseCheck::currentTag()
{
#ifdef QTMDVIEW_RELEASE_TAG
    return QStringLiteral(QTMDVIEW_RELEASE_TAG);
#else
    return QString();
#endif
}

QUrl ReleaseCheck::releasesPage()
{
    return QUrl(QString::fromLatin1(releasesUrl));
}

bool ReleaseCheck::parseTag(const QString &tag, QVersionNumber *version, QString *built)
{
    // the version, a dash and the minute of the build; whatever follows does not count
    static const QRegularExpression form(QStringLiteral("^v?(\\d+(?:\\.\\d+)*)-(\\d{12})"));
    const QRegularExpressionMatch match = form.match(tag.trimmed());
    if (!match.hasMatch())
        return false;
    if (version)
        *version = QVersionNumber::fromString(match.captured(1));
    if (built)
        *built = match.captured(2);
    return true;
}

bool ReleaseCheck::isNewer(const QString &tag, const QString &than)
{
    QVersionNumber version;
    QVersionNumber ours;
    QString built;
    QString ourBuilt;
    if (!parseTag(tag, &version, &built) || !parseTag(than, &ours, &ourBuilt))
        return false;
    const int byVersion = QVersionNumber::compare(version, ours);
    return byVersion != 0 ? byVersion > 0 : built > ourBuilt;
}

ReleaseCheck::Release ReleaseCheck::parse(const QByteArray &json)
{
    Release release;
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject())
        return Release();
    const QJsonObject root = document.object();
    const QString tag = root.value(QStringLiteral("tag_name")).toString();
    QVersionNumber version;
    if (!parseTag(tag, &version, &release.built) || root.value(QStringLiteral("draft")).toBool())
        return Release();
    release.tag = tag;
    // as written ("0.02"): QVersionNumber, which compares them, would write it "0.2"
    release.version = tag.trimmed().section(u'-', 0, 0);
    if (release.version.startsWith(u'v'))
        release.version.remove(0, 1);
    release.title = root.value(QStringLiteral("name")).toString();
    release.notes = root.value(QStringLiteral("body")).toString();
    release.page = QUrl(root.value(QStringLiteral("html_url")).toString());
    const QJsonArray assets = root.value(QStringLiteral("assets")).toArray();
    for (const QJsonValue &item : assets) {
        const QJsonObject file = item.toObject();
        Asset asset;
        asset.name = file.value(QStringLiteral("name")).toString();
        asset.url = QUrl(file.value(QStringLiteral("browser_download_url")).toString());
        asset.size = qint64(file.value(QStringLiteral("size")).toDouble());
        // "sha256:<hex>" for files uploaded since GitHub keeps them
        const QString digest = file.value(QStringLiteral("digest")).toString();
        if (digest.startsWith(QLatin1String("sha256:")))
            asset.sha256 = digest.mid(7).toLatin1().toLower();
        // only GitHub's own addresses over HTTPS: the file is downloaded and run from there
        if (!asset.name.isEmpty() && asset.url.scheme() == QStringLiteral("https"))
            release.assets.append(asset);
    }
    return release;
}

void ReleaseCheck::check()
{
    QNetworkRequest request{QUrl(QString::fromLatin1(latestUrl))};
    // GitHub answers only those who say who they are
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("qtmdview"));
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setTransferTimeout(timeoutMs);
    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit failed(reply->errorString());
            return;
        }
        const Release latest = parse(reply->read(maxAnswer));
        if (!latest.isValid()) {
            emit failed(tr("The answer about the latest release could not be read."));
            return;
        }
        if (isNewer(latest.tag, currentTag()))
            emit newer(latest);
        else
            emit upToDate();
    });
}
