#include "hubengine.h"
#include "feedcheck.h"
#include "pccheck.h"

#include <QCoreApplication>
#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>

#ifdef Q_OS_WIN
#include <QProcess>
#endif

#ifndef ASIMAOS_HUB_FEED
#define ASIMAOS_HUB_FEED ""
#endif

namespace {

// The editions (D71), by their os-release ID, which is also their file names' first part and the
// feed's productId.
const QString kMain = QStringLiteral("asimaos");
const QString kLts = QStringLiteral("asimaos-lts");

struct RunningAsima {
    QString product;
    QString version;
};

// The running Asima OS, read from the host's os-release.
RunningAsima runningAsima()
{
    for (const QString &path : {QStringLiteral("/etc/os-release"), QStringLiteral("/usr/lib/os-release")}) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QString text = QString::fromUtf8(f.readAll());
        const QRegularExpressionMatch idMatch = QRegularExpression(QStringLiteral("^ID=\"?([a-z0-9-]+)"),
                                                                   QRegularExpression::MultilineOption).match(text);
        if (!idMatch.hasMatch())
            continue;
        const QString id = idMatch.captured(1);
        if (id != kMain && id != kLts)
            continue;
        QRegularExpressionMatch versionMatch = QRegularExpression(QStringLiteral("^IMAGE_VERSION=\"?([0-9.]+)"),
                                                                 QRegularExpression::MultilineOption).match(text);
        return {id, versionMatch.hasMatch() ? versionMatch.captured(1) : QString()};
    }
    return {QString(), QString()};
}

// A feed made before products were split is Main, so old signed feeds keep working.
QString feedProductId(const QJsonObject &release)
{
    const QString product = release.value(QStringLiteral("productId")).toString();
    return product.isEmpty() ? kMain : product;
}

// The release's own name (the version, e.g. "2027.01.02"; older feeds had "Stable 1.12.1"), with the edition's name for feeds that do not
// carry one.
QString releaseName(const QJsonObject &release)
{
    const QString name = release.value(QStringLiteral("name")).toString().trimmed();
    return name.isEmpty() ? HubEngine::editionName(feedProductId(release)) : name;
}

// A release the person is offered: a real version number, and stable unless test versions are on.
bool offered(const QJsonObject &release, bool testVersions)
{
    // YYYY.MM.N (2027.01.02) and the earlier YYYY.MM.DD.N (including the migration 2027.01.02.1).
    static const QRegularExpression versionRx(QStringLiteral("^\\d{4}\\.\\d{2}\\.(?:\\d{2}\\.\\d+|\\d+)$"));
    const bool stable = release.value("channel").toString() == QLatin1String("stable");
    return versionRx.match(release.value("version").toString()).hasMatch() && (stable || testVersions);
}

// A file the feed points to: an https address, a size and a SHA-256, or nothing. Its mirrors (other
// https addresses of the same file) are tried in turn when the address doesn't answer.
QVariantMap fileEntry(const QJsonObject &o)
{
    const QUrl url(o.value("url").toString());
    const QString sha = o.value("sha256").toString().toLower();
    static const QRegularExpression hexRx(QStringLiteral("^[0-9a-f]{64}$"));
    if (!url.isValid() || url.scheme() != QLatin1String("https") || !hexRx.match(sha).hasMatch())
        return {};
    QStringList mirrors;
    for (const QJsonValue &m : o.value("mirrors").toArray()) {
        const QUrl mirror(m.toString());
        if (mirror.isValid() && mirror.scheme() == QLatin1String("https") && !mirror.host().isEmpty())
            mirrors << mirror.toString();
    }
    return QVariantMap{{"url", url.toString()}, {"size", o.value("size").toDouble()}, {"sha256", sha}, {"mirrors", mirrors}};
}

// A download's state before it starts.
QVariantMap idleDownload()
{
    return {{"active", false}, {"received", 0.0}, {"total", 0.0}, {"done", false}, {"file", QString()}, {"error", QString()}};
}

QVariantMap idleCheck()
{
    return {{"state", QString()}, {"progress", 0.0}, {"message", QString()}};
}

QVariantMap idleHubUpdate()
{
    return {{"version", QString()}, {"newer", false}, {"state", QString()}, {"received", 0.0},
            {"total", 0.0}, {"error", QString()}, {"file", QString()}, {"url", QString()},
            {"size", 0.0}, {"sha256", QString()}, {"mirrors", QStringList()}};
}

QString niceDate(const QString &iso)
{
    const QDate d = QDate::fromString(iso, Qt::ISODate);
    return d.isValid() ? QLocale().toString(d, QLocale::LongFormat) : iso;
}

} // namespace

HubEngine::HubEngine(bool demo, QObject *parent)
    : QObject(parent)
    , m_demo(demo)
{
    m_download = idleDownload();
    m_isoDownload = idleDownload();
    m_isoCheck = idleCheck();
    m_hubUpdate = idleHubUpdate();
    m_edition = kMain;
    if (m_demo) {
        loadDemo();
        return;
    }
    m_pcCheck = PcCheck::run();
    const RunningAsima running = runningAsima();
    m_product = running.product;
    m_installed = running.version;
    // On Asima OS its own edition comes first; elsewhere Asima OS does.
    if (!m_product.isEmpty())
        m_edition = m_product;
    m_testVersions = QSettings().value(QStringLiteral("Updates/testVersions"), false).toBool();
    const QString feed = qEnvironmentVariableIsSet("ASIMAOS_HUB_FEED") ? qEnvironmentVariable("ASIMAOS_HUB_FEED")
                                                                      : QStringLiteral(ASIMAOS_HUB_FEED);
    m_builtinFeed = feed.startsWith(QLatin1String("https://")) ? feed : QString();
    m_net = new QNetworkAccessManager(this);
    m_feedState = enabledFeeds().isEmpty() ? QStringLiteral("unset") : QString();
    refresh();
}

HubEngine::~HubEngine()
{
    // A chosen ISO still being checked: stop, and wait for the thread before the engine goes.
    if (m_isoThread) {
        m_isoCancel = true;
        m_isoThread->wait();
    }
}

int HubEngine::compareVersions(const QString &a, const QString &b)
{
    const QStringList x = a.split(QLatin1Char('.')), y = b.split(QLatin1Char('.'));
    for (int i = 0; i < qMax(x.size(), y.size()); ++i) {
        const int p = x.value(i).toInt(), q = y.value(i).toInt();
        if (p != q)
            return p < q ? -1 : 1;
    }
    return 0;
}

// ───────────────────────────────────────────────────────────────────────── the editions (D75)

QString HubEngine::editionName(const QString &edition)
{
    return edition == kLts ? QStringLiteral("Asima OS Cosmic") : QStringLiteral("Asima OS");
}

QVariantList HubEngine::editions() const
{
    QVariantList out;
    for (const QString &id : {kMain, kLts}) {
        out << QVariantMap{
            {"id", id},
            {"name", editionName(id)},
            {"summary", id == kLts
                            ? tr("The COSMIC desktop on the same kernel and base as Asima OS, built Rust-first as its own product tree. The same system underneath, with the same apps and protection.")
                            : tr("KDE Plasma and the newest Linux kernel. New features and drivers arrive here first.")},
            {"version", newestOf(id).value("version").toString()},
            {"running", id == m_product},
        };
    }
    return out;
}

void HubEngine::setEdition(const QString &edition)
{
    if ((edition != kMain && edition != kLts) || edition == m_edition)
        return;
    if (m_reply) {
        // The download running is the edition shown: it finishes or pauses first.
        emit toast(tr("Pause the download first."), QStringLiteral("warn"));
        emit feedChanged();   // the edition switch goes back
        return;
    }
    m_edition = edition;
    if (!m_feed.isEmpty())
        applyFeed(m_feed);
    else
        emit feedChanged();
}

QJsonObject HubEngine::newestOf(const QString &edition) const
{
    QJsonObject best;
    for (const QJsonValue &v : m_feed.value("releases").toArray()) {
        const QJsonObject r = v.toObject();
        if (feedProductId(r) != edition || !offered(r, m_testVersions))
            continue;
        if (best.isEmpty() || compareVersions(r.value("version").toString(), best.value("version").toString()) > 0)
            best = r;
    }
    return best;
}

// ───────────────────────────────────────────────────────────────────────── the feed

void HubEngine::refresh()
{
    if (m_demo || enabledFeeds().isEmpty())
        return;
    m_feedState = QStringLiteral("loading");
    emit feedChanged();
    tryFeed(0, QString());
}

// The feed from one source, then its signature (feed.json.sig next to it); nothing is used until
// both are here and the signature verifies with the feed key built into Asima Hub. A source that
// fails hands over to the next one.
void HubEngine::tryFeed(int index, const QString &lastError)
{
    const QStringList feeds = enabledFeeds();
    if (index >= feeds.size())
        return failFeed(lastError.isEmpty() ? tr("The release server could not be reached. Check the internet connection.") : lastError);
    const QUrl url(feeds.at(index));
    QNetworkRequest req(url);
    req.setTransferTimeout(30000);
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, index] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return tryFeed(index + 1, tr("The release server could not be reached. Check the internet connection."));
        const QByteArray data = reply->readAll();
        QUrl sigUrl = url;
        sigUrl.setPath(url.path() + QStringLiteral(".sig"));
        QNetworkRequest sigReq(sigUrl);
        sigReq.setTransferTimeout(30000);
        QNetworkReply *sigReply = m_net->get(sigReq);
        connect(sigReply, &QNetworkReply::finished, this, [this, sigReply, data, url, index] {
            sigReply->deleteLater();
            QString error;
            if (sigReply->error() != QNetworkReply::NoError)
                return tryFeed(index + 1, tr("The release server's news aren't signed, so Asima Hub doesn't show them."));
            if (!loadFeed(data, sigReply->readAll(), FeedCheck::feedKey(), &error))
                return tryFeed(index + 1, error);
            m_feedUrl = url;
        });
    });
}

void HubEngine::setTestVersions(bool on, bool remember)
{
    if (on == m_testVersions)
        return;
    m_testVersions = on;
    if (remember && !m_demo)
        QSettings().setValue(QStringLiteral("Updates/testVersions"), on);
    if (!m_feed.isEmpty())
        applyFeed(m_feed);
    else
        emit feedChanged();
}

// ───────────────────────────────────────────────────────────────────────── sources (Stable 1.12)

QStringList HubEngine::enabledFeeds() const
{
    QSettings settings;
    QStringList out;
    if (!m_builtinFeed.isEmpty())
        out << m_builtinFeed;   // this version's: only an update of the Hub changes it
    const QStringList off = settings.value(QStringLiteral("Sources/feedsOff")).toStringList();
    for (const QString &f : settings.value(QStringLiteral("Sources/feeds")).toStringList())
        if (!off.contains(f) && !out.contains(f))
            out << f;
    return out;
}

QVariantList HubEngine::feedSources() const
{
    QSettings settings;
    QVariantList out;
    if (!m_builtinFeed.isEmpty())
        out << QVariantMap{{"url", m_builtinFeed}, {"builtin", true}, {"enabled", true}};
    const QStringList off = settings.value(QStringLiteral("Sources/feedsOff")).toStringList();
    for (const QString &f : settings.value(QStringLiteral("Sources/feeds")).toStringList())
        out << QVariantMap{{"url", f}, {"builtin", false}, {"enabled", !off.contains(f)}};
    return out;
}

QVariantList HubEngine::downloadSources() const
{
    QVariantList out;
    for (const QString &m : QSettings().value(QStringLiteral("Sources/mirrors")).toStringList())
        out << QVariantMap{{"url", m}};
    return out;
}

namespace {
bool safeAddress(const QString &url)
{
    const QUrl u(url);
    return u.isValid() && u.scheme() == QLatin1String("https") && !u.host().isEmpty();
}
} // namespace

void HubEngine::addFeedSource(const QString &url)
{
    const QString clean = url.trimmed();
    if (!safeAddress(clean))
        return emit toast(tr("A source needs an https:// address."), QStringLiteral("warn"));
    QSettings settings;
    QStringList feeds = settings.value(QStringLiteral("Sources/feeds")).toStringList();
    if (!feeds.contains(clean) && clean != m_builtinFeed)
        feeds << clean;
    settings.setValue(QStringLiteral("Sources/feeds"), feeds);
    emit sourcesChanged();
    refresh();
}

void HubEngine::removeFeedSource(const QString &url)
{
    QSettings settings;
    QStringList feeds = settings.value(QStringLiteral("Sources/feeds")).toStringList();
    feeds.removeAll(url);
    settings.setValue(QStringLiteral("Sources/feeds"), feeds);
    emit sourcesChanged();
}

void HubEngine::setFeedSourceEnabled(const QString &url, bool on)
{
    if (url == m_builtinFeed)
        return;   // this version's source stays
    QSettings settings;
    QStringList off = settings.value(QStringLiteral("Sources/feedsOff")).toStringList();
    off.removeAll(url);
    if (!on)
        off << url;
    settings.setValue(QStringLiteral("Sources/feedsOff"), off);
    emit sourcesChanged();
    refresh();
}

void HubEngine::addDownloadSource(const QString &url)
{
    QString clean = url.trimmed();
    while (clean.endsWith(QLatin1Char('/')))
        clean.chop(1);
    if (!safeAddress(clean))
        return emit toast(tr("A source needs an https:// address."), QStringLiteral("warn"));
    QSettings settings;
    QStringList mirrors = settings.value(QStringLiteral("Sources/mirrors")).toStringList();
    if (!mirrors.contains(clean))
        mirrors << clean;
    settings.setValue(QStringLiteral("Sources/mirrors"), mirrors);
    emit sourcesChanged();
}

void HubEngine::removeDownloadSource(const QString &url)
{
    QSettings settings;
    QStringList mirrors = settings.value(QStringLiteral("Sources/mirrors")).toStringList();
    mirrors.removeAll(url);
    settings.setValue(QStringLiteral("Sources/mirrors"), mirrors);
    emit sourcesChanged();
}

// ───────────────────────────────────────────────────────────────────────── reading the feed

bool HubEngine::loadFeed(const QByteArray &data, const QByteArray &signature, const QByteArray &key, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (!FeedCheck::verify(data, signature, key))
        return fail(tr("The release server's news aren't signed by Asima OS, so Asima Hub doesn't show them."));
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject() || doc.object().value("format").toInt() != 2)
        return fail(tr("The release server sent something this version of Asima Hub doesn't understand. Update Asima Hub."));
    applyFeed(doc.object());
    return true;
}

void HubEngine::failFeed(const QString &message)
{
    m_feedState = QStringLiteral("error");
    m_feedError = message;
    emit feedChanged();
}

void HubEngine::applyFeed(const QJsonObject &feed)
{
    m_feed = feed;
    // The signed feed carries both editions: the one shown is listed, newest first.
    QList<QJsonObject> list;
    for (const QJsonValue &v : feed.value("releases").toArray()) {
        const QJsonObject r = v.toObject();
        if (feedProductId(r) == m_edition && offered(r, m_testVersions))
            list.append(r);
    }
    std::sort(list.begin(), list.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return compareVersions(a.value("version").toString(), b.value("version").toString()) > 0;
    });
    const bool here = installedHere();
    m_releases.clear();
    for (const QJsonObject &r : list) {
        m_releases.append(QVariantMap{
            {"version", r.value("version").toString()},
            {"name", releaseName(r)},
            {"product", feedProductId(r)},
            {"productId", feedProductId(r)},
            {"date", niceDate(r.value("date").toString())},
            {"notes", r.value("notes").toArray().toVariantList()},
            {"current", here && r.value("version").toString() == m_installed},
            {"test", r.value("channel").toString() != QLatin1String("stable")},
        });
    }
    // Another release is offered now (a new one, the other edition, test versions switched): its
    // own download state, unless a download is running.
    const QString shownBefore = m_latest.value("productId").toString() + QLatin1Char('/') + m_latest.value("version").toString();
    const QString shownNow = list.isEmpty() ? QString() : m_edition + QLatin1Char('/') + list.first().value("version").toString();
    if (shownNow != shownBefore) {
        if (!m_download.value("active").toBool())
            m_download = idleDownload();
        if (!m_isoDownload.value("active").toBool())
            m_isoDownload = idleDownload();
    }
    m_latest.clear();
    if (!list.isEmpty()) {
        const QJsonObject r = list.first();
        const QString version = r.value("version").toString();
        const QVariantMap update = fileEntry(r.value("update").toObject());
        m_latest = QVariantMap{
            {"version", version},
            {"name", releaseName(r)},
            {"product", feedProductId(r)},
            {"productId", feedProductId(r)},
            {"channel", r.value("channel").toString()},
            {"test", r.value("channel").toString() != QLatin1String("stable")},
            {"date", niceDate(r.value("date").toString())},
            {"size", update.value("size").toDouble()},
            {"notes", r.value("notes").toArray().toVariantList()},
            // Newer than the version running here; to another computer every release is new.
            {"newer", !here || m_installed.isEmpty() || compareVersions(version, m_installed) > 0},
            {"url", update.value("url").toString()},
            {"mirrors", update.value("mirrors")},
            {"sha256", update.value("sha256").toString()},
            {"iso", fileEntry(r.value("iso").toObject())},
        };
        // Downloaded before: ready to install, or to write.
        const QString updateFile = targetPath(QStringLiteral("update"), m_edition, version);
        if (QFileInfo::exists(updateFile) && !m_download.value("active").toBool())
            m_download.insert({{"done", true}, {"file", updateFile}, {"received", m_latest.value("size")}, {"total", m_latest.value("size")}});
        const QVariantMap iso = m_latest.value("iso").toMap();
        const QString isoFile = targetPath(QStringLiteral("iso"), m_edition, version);
        if (!iso.isEmpty() && QFileInfo::exists(isoFile) && !m_isoDownload.value("active").toBool())
            m_isoDownload.insert({{"done", true}, {"file", isoFile}, {"received", iso.value("size")}, {"total", iso.value("size")}});
    }
    emit downloadChanged();
    // News, newest first.
    QList<QJsonObject> news;
    for (const QJsonValue &v : feed.value("news").toArray()) {
        const QJsonObject n = v.toObject();
        if (QDate::fromString(n.value("date").toString(), Qt::ISODate).isValid() && !n.value("title").toString().isEmpty())
            news.append(n);
    }
    std::sort(news.begin(), news.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value("date").toString() > b.value("date").toString();
    });
    m_news.clear();
    for (const QJsonObject &n : news) {
        const QUrl link(n.value("link").toString());
        m_news.append(QVariantMap{{"date", niceDate(n.value("date").toString())}, {"title", n.value("title").toString()},
                                  {"text", n.value("text").toString()},
                                  {"link", link.isValid() && link.scheme() == QLatin1String("https") ? link.toString() : QString()}});
    }
    // Asima Hub's own newest version (D89): a newer one in the signed feed is offered as a
    // self-update; its file, size and SHA-256 come from the signed feed like any other download.
#ifdef Q_OS_WIN
    const QString platformKey = QStringLiteral("windows");
#else
    const QString platformKey = QStringLiteral("linux");
#endif
    const QJsonObject hubObject = feed.value(QStringLiteral("hub")).toObject();
    const QString hubVersion = hubObject.value(QStringLiteral("version")).toString();
    const QVariantMap hubAsset = fileEntry(hubObject.value(platformKey).toObject());
    const bool hubNewer = !hubVersion.isEmpty()
                          && compareVersions(hubVersion, QCoreApplication::applicationVersion()) > 0;
    if (m_hubUpdate.value("state").toString() != QLatin1String("downloading")) {
        QVariantMap next = idleHubUpdate();
        if (hubNewer && !hubAsset.isEmpty()) {
            next.insert("version", hubVersion);
            next.insert("newer", true);
            next.insert("url", hubAsset.value("url"));
            next.insert("size", hubAsset.value("size"));
            next.insert("sha256", hubAsset.value("sha256"));
            next.insert("mirrors", hubAsset.value("mirrors"));
            next.insert("total", hubAsset.value("size"));
        }
        m_hubUpdate = next;
        emit hubUpdateChanged();
    }
    m_feedState = QStringLiteral("ok");
    m_feedError.clear();
    emit feedChanged();
    refreshIsoFiles();
}

// ───────────────────────────────────────────────────────────────────────── downloads

QString HubEngine::targetPath(const QString &kind, const QString &edition, const QString &version) const
{
    // The names the build gives them: asimaos-VERSION-x86_64.iso, asimaos-lts-VERSION-x86_64.aosupd.
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString name = QStringLiteral("%1-%2-x86_64.%3")
                             .arg(edition, version, kind == QLatin1String("iso") ? QStringLiteral("iso") : QStringLiteral("aosupd"));
    return QDir(dir.isEmpty() ? QDir::homePath() : dir).filePath(name);
}

QVariantMap &HubEngine::stateOf(const QString &kind)
{
    return kind == QLatin1String("iso") ? m_isoDownload : m_download;
}

void HubEngine::setDownload(const QString &kind, const QVariantMap &changes)
{
    QVariantMap &state = stateOf(kind);
    for (auto it = changes.begin(); it != changes.end(); ++it)
        state.insert(it.key(), it.value());
    emit downloadChanged();
}

void HubEngine::downloadLatest()
{
    startDownload(QStringLiteral("update"));
}

void HubEngine::downloadIso()
{
    startDownload(QStringLiteral("iso"));
}

// The update file or the ISO: one download at a time, into the Downloads folder, resumed where it
// stopped, and kept only when its SHA-256 matches the signed feed.
void HubEngine::startDownload(const QString &kind)
{
    if (m_demo) {
        setDemoState(kind == QLatin1String("iso") ? QStringLiteral("iso-downloading") : QStringLiteral("downloading"));
        return;
    }
    if (m_latest.isEmpty() || m_reply)
        return;
    const QVariantMap entry = kind == QLatin1String("iso") ? m_latest.value("iso").toMap() : m_latest;
    const QUrl url(entry.value("url").toString());
    m_expectedSha = entry.value("sha256").toString();
    m_expectedSize = qint64(entry.value("size").toDouble());
    if (!url.isValid() || url.scheme() != QLatin1String("https") || m_expectedSha.size() != 64) {
        emit toast(tr("The release server lists this file without a safe address or checksum."), QStringLiteral("error"));
        return;
    }
    m_activeKind = kind;
    m_activeTarget = targetPath(kind, m_edition, m_latest.value("version").toString());
    // After the feed's address: the feed's own mirrors of the file, then the person's download
    // sources with the same file name.
    m_downloadTries = entry.value("mirrors").toStringList();
    for (const QVariant &m : downloadSources())
        m_downloadTries << m.toMap().value("url").toString() + QLatin1Char('/') + url.fileName();
    fetchDownload(kind, url);
}

void HubEngine::fetchDownload(const QString &kind, const QUrl &url)
{
    const QString target = m_activeTarget;
    m_part.setFileName(target + QStringLiteral(".part"));
    m_hash.reset();
    QNetworkRequest req(url);
    // A download that was cut off continues where it stopped (the part so far is hashed again).
    qint64 have = 0;
    if (m_part.exists() && m_part.open(QIODevice::ReadOnly)) {
        while (!m_part.atEnd())
            m_hash.addData(m_part.read(1 << 20));
        have = m_part.size();
        m_part.close();
        req.setRawHeader("Range", "bytes=" + QByteArray::number(have) + "-");
    }
    if (!m_part.open(QIODevice::Append)) {
        emit toast(tr("The Downloads folder can't be written to."), QStringLiteral("error"));
        return;
    }
    setDownload(kind, {{"active", true}, {"done", false}, {"error", QString()}, {"received", double(have)},
                       {"total", double(m_expectedSize)}, {"file", QString()}});
    m_reply = m_net->get(req);
    connect(m_reply, &QNetworkReply::metaDataChanged, this, [this, kind, have] {
        // The server ignored the range: start from the beginning.
        if (have > 0 && m_reply && m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200) {
            m_part.resize(0);
            m_hash.reset();
            setDownload(kind, {{"received", 0.0}});
        }
    });
    connect(m_reply, &QNetworkReply::readyRead, this, [this, kind] {
        const QByteArray data = m_reply->readAll();
        m_part.write(data);
        m_hash.addData(data);
        setDownload(kind, {{"received", double(m_part.size())}});
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, kind, target] {
        const bool cancelled = m_reply->error() == QNetworkReply::OperationCanceledError;
        const bool failed = m_reply->error() != QNetworkReply::NoError;
        m_reply->deleteLater();
        m_reply = nullptr;
        m_part.close();
        if (cancelled) {
            setDownload(kind, {{"active", false}});
            return;
        }
        if (failed && !m_downloadTries.isEmpty()) {
            // The next mirror continues from what arrived so far (the checksum covers it all).
            fetchDownload(kind, QUrl(m_downloadTries.takeFirst()));
            return;
        }
        if (failed) {
            setDownload(kind, {{"active", false}, {"error", tr("The download stopped. It continues where it stopped when you try again.")}});
            return;
        }
        const QString sha = QString::fromLatin1(m_hash.result().toHex());
        if (sha != m_expectedSha || (m_expectedSize > 0 && m_part.size() != m_expectedSize)) {
            m_part.remove();
            setDownload(kind, {{"active", false}, {"error", tr("The download was damaged and has been deleted. Try again.")}});
            return;
        }
        QFile::remove(target);
        m_part.rename(target);
        setDownload(kind, {{"active", false}, {"done", true}, {"file", target}});
        if (kind == QLatin1String("iso")) {
            refreshIsoFiles();
            emit toast(tr("Downloaded and checked. Write it to a USB stick next."), QStringLiteral("ok"));
        } else {
            emit toast(installedHere() ? tr("Downloaded and checked. Install it with Asima Updater.")
                                       : tr("Downloaded and checked. Open it in Asima Updater on the computer it is for."),
                       QStringLiteral("ok"));
        }
    });
}

void HubEngine::cancelDownload()
{
    if (m_demo) {
        setDownload(QStringLiteral("update"), {{"active", false}, {"received", 0.0}});
        setDownload(QStringLiteral("iso"), {{"active", false}, {"received", 0.0}});
        return;
    }
    if (m_reply)
        m_reply->abort();
}

// Asima Hub's own update (D89). One download at a time, like the OS files; the file is kept only
// when its SHA-256 and size match the signed feed.
void HubEngine::updateHub()
{
    if (m_demo) {
        emit toast(tr("Updates Asima Hub to %1.").arg(m_hubUpdate.value("version").toString()), QStringLiteral("info"));
        return;
    }
    if (m_hubUpdate.value("state").toString() == QLatin1String("ready")) {
        showDownload(QStringLiteral("hub"));
        return;
    }
    if (!m_hubUpdate.value("newer").toBool() || m_hubReply)
        return;
    if (m_reply) {
        emit toast(tr("Pause the download first."), QStringLiteral("warn"));
        return;
    }
    const QUrl url(m_hubUpdate.value("url").toString());
    m_hubExpectedSha = m_hubUpdate.value("sha256").toString();
    m_hubExpectedSize = qint64(m_hubUpdate.value("size").toDouble());
    if (!url.isValid() || url.scheme() != QLatin1String("https") || m_hubExpectedSha.size() != 64) {
        emit toast(tr("The release server lists Asima Hub without a safe address or checksum."), QStringLiteral("error"));
        return;
    }
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty()) {
        // The running AppImage: the new one is written beside it and replaces it.
        m_hubTarget = appImage;
    } else {
        const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        const QString dir = downloads.isEmpty() ? QDir::homePath() : downloads;
#ifdef Q_OS_WIN
        m_hubTarget = QDir(dir).filePath(QStringLiteral("AsimaHub-Setup-x86_64.exe"));
#else
        m_hubTarget = QDir(dir).filePath(QStringLiteral("AsimaHub-x86_64.AppImage"));
#endif
    }
    m_hubTries = m_hubUpdate.value("mirrors").toStringList();
    m_hubUpdate.insert("state", QStringLiteral("downloading"));
    m_hubUpdate.insert("error", QString());
    m_hubUpdate.insert("received", 0.0);
    m_hubUpdate.insert("total", double(m_hubExpectedSize));
    emit hubUpdateChanged();
    fetchHubUpdate(url);
}

void HubEngine::fetchHubUpdate(const QUrl &url)
{
    m_hubPart.setFileName(m_hubTarget + QStringLiteral(".part"));
    m_hubHash.reset();
    if (!m_hubPart.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        m_hubUpdate.insert("state", QString());
        m_hubUpdate.insert("error", tr("The folder can't be written to."));
        emit hubUpdateChanged();
        emit toast(tr("The folder can't be written to."), QStringLiteral("error"));
        return;
    }
    QNetworkRequest req(url);
    req.setTransferTimeout(30000);
    m_hubReply = m_net->get(req);
    connect(m_hubReply, &QNetworkReply::readyRead, this, [this] {
        const QByteArray data = m_hubReply->readAll();
        m_hubPart.write(data);
        m_hubHash.addData(data);
        m_hubUpdate.insert("received", double(m_hubPart.size()));
        emit hubUpdateChanged();
    });
    connect(m_hubReply, &QNetworkReply::finished, this, [this] {
        const bool failed = m_hubReply->error() != QNetworkReply::NoError;
        m_hubReply->deleteLater();
        m_hubReply = nullptr;
        m_hubPart.close();
        if (failed && !m_hubTries.isEmpty()) {
            fetchHubUpdate(QUrl(m_hubTries.takeFirst()));
            return;
        }
        if (failed) {
            m_hubPart.remove();
            m_hubUpdate.insert("state", QString());
            m_hubUpdate.insert("error", tr("The download stopped. Try again."));
            emit hubUpdateChanged();
            return;
        }
        const QString sha = QString::fromLatin1(m_hubHash.result().toHex());
        if (sha != m_hubExpectedSha || (m_hubExpectedSize > 0 && m_hubPart.size() != m_hubExpectedSize)) {
            m_hubPart.remove();
            m_hubUpdate.insert("state", QString());
            m_hubUpdate.insert("error", tr("The download was damaged and has been deleted. Try again."));
            emit hubUpdateChanged();
            return;
        }
        const bool inPlace = !qEnvironmentVariable("APPIMAGE").isEmpty()
                             && m_hubTarget == qEnvironmentVariable("APPIMAGE");
        QFile::remove(m_hubTarget);
        if (!m_hubPart.rename(m_hubTarget)) {
            m_hubUpdate.insert("state", QString());
            m_hubUpdate.insert("error", tr("The update couldn't be put in place."));
            emit hubUpdateChanged();
            return;
        }
        QFile::setPermissions(m_hubTarget, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                                              | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                                              | QFileDevice::ReadOther | QFileDevice::ExeOther);
#ifdef Q_OS_WIN
        Q_UNUSED(inPlace);
        m_hubUpdate.insert("state", QStringLiteral("done"));
        m_hubUpdate.insert("file", m_hubTarget);
        emit hubUpdateChanged();
        emit toast(tr("Starting the Asima Hub installer. It closes Asima Hub to update it."), QStringLiteral("ok"));
        QProcess::startDetached(m_hubTarget, {});
        QCoreApplication::quit();
#else
        if (inPlace) {
            m_hubUpdate.insert("state", QStringLiteral("done"));
            m_hubUpdate.insert("file", m_hubTarget);
            emit hubUpdateChanged();
            emit toast(tr("Asima Hub is updated and starts again."), QStringLiteral("ok"));
            QProcess::startDetached(m_hubTarget, {});
            QCoreApplication::quit();
        } else {
            m_hubUpdate.insert("state", QStringLiteral("ready"));
            m_hubUpdate.insert("file", m_hubTarget);
            emit hubUpdateChanged();
            emit toast(tr("Downloaded and checked. Run the new Asima Hub from your Downloads folder."), QStringLiteral("ok"));
        }
#endif
    });
}

void HubEngine::openInUpdater()
{
    const QString file = m_download.value("file").toString();
    // Asima Updater opens .aosupd files: it checks the signature and installs.
    if (m_demo || !QDesktopServices::openUrl(QUrl::fromLocalFile(file)))
        emit toast(tr("Opens the update in Asima Updater."), QStringLiteral("info"));
}

void HubEngine::showDownload(const QString &kind)
{
    const QString file = kind == QLatin1String("hub") ? m_hubUpdate.value("file").toString()
                                                      : stateOf(kind).value("file").toString();
    const QString dir = QFileInfo(file).absolutePath();
    if (m_demo || file.isEmpty() || !QDesktopServices::openUrl(QUrl::fromLocalFile(dir)))
        emit toast(tr("The file is in your Downloads folder."), QStringLiteral("info"));
}

void HubEngine::openLink(const QString &url)
{
    if (m_demo || !QDesktopServices::openUrl(QUrl(url)))
        emit toast(tr("Opens %1 in the web browser.").arg(QUrl(url).host()), QStringLiteral("info"));
}

// ───────────────────────────────────────────────────────────────────────── ISOs for a USB stick

void HubEngine::refreshIsoFiles()
{
    QVariantList files;
    QStringList seen;
    for (const QString &edition : {kMain, kLts}) {
        QString file, version;
        QVariantMap iso;
        if (edition == m_edition) {
            // The edition shown: its download, finished now or before.
            if (m_isoDownload.value("done").toBool()) {
                file = m_isoDownload.value("file").toString();
                version = m_latest.value("version").toString();
                iso = m_latest.value("iso").toMap();
            }
        } else if (!m_demo) {
            // The other edition: its newest ISO, when it was downloaded before.
            const QJsonObject r = newestOf(edition);
            version = r.value("version").toString();
            iso = fileEntry(r.value("iso").toObject());
            if (!iso.isEmpty() && QFileInfo::exists(targetPath(QStringLiteral("iso"), edition, version)))
                file = targetPath(QStringLiteral("iso"), edition, version);
        }
        if (file.isEmpty() || iso.isEmpty())
            continue;
        seen << file;
        files << QVariantMap{{"file", file}, {"name", QStringLiteral("%1 %2").arg(editionName(edition), version)},
                             {"detail", tr("Downloaded with Asima Hub and checked")}, {"sha256", iso.value("sha256")},
                             {"size", iso.value("size")}, {"edition", edition}, {"version", version}};
    }
    if (!m_chosenIso.isEmpty() && !seen.contains(m_chosenIso.value("file").toString()))
        files << m_chosenIso;
    m_isoFiles = files;
    emit isoFilesChanged();
}

QVariantMap HubEngine::releaseOfIso(const QString &sha256) const
{
    const QString sha = sha256.toLower();
    for (const QJsonValue &v : m_feed.value("releases").toArray()) {
        const QJsonObject r = v.toObject();
        const QString edition = feedProductId(r);
        // Any channel: a test version's ISO is as signed as a stable one's.
        if ((edition != kMain && edition != kLts) || !offered(r, true))
            continue;
        const QVariantMap iso = fileEntry(r.value("iso").toObject());
        if (iso.isEmpty() || iso.value("sha256").toString() != sha)
            continue;
        const QString version = r.value("version").toString();
        const QString feedName = r.value("name").toString().trimmed();
        // Older feeds have no release name. Keep the edition and version there; only a named
        // release replaces the version with its own name.
        const QString label = feedName.isEmpty() ? version : feedName;
        return {{"edition", edition}, {"version", version},
                {"name", QStringLiteral("%1 %2").arg(editionName(edition), label)},
                {"test", r.value("channel").toString() != QLatin1String("stable")}, {"size", iso.value("size")}};
    }
    return {};
}

void HubEngine::chooseIso(const QUrl &url)
{
    if (m_isoThread)
        return;
    if (m_demo) {
        setDemoState(QStringLiteral("iso-chosen"));
        return;
    }
    const QString file = url.isLocalFile() ? url.toLocalFile() : url.toString();
    const QFileInfo info(file);
    if (!info.isFile() || !info.isReadable()) {
        m_isoCheck = {{"state", QStringLiteral("error")}, {"progress", 0.0}, {"message", tr("This file can't be read.")}};
        emit isoFilesChanged();
        return;
    }
    if (m_feed.isEmpty()) {
        m_isoCheck = {{"state", QStringLiteral("error")}, {"progress", 0.0},
                      {"message", tr("An ISO is checked against the release server's signed list, which can't be reached right now. Try again once it can.")}};
        emit isoFilesChanged();
        return;
    }
    m_isoCancel = false;
    m_isoCheck = {{"state", QStringLiteral("checking")}, {"progress", 0.0}, {"message", tr("Checking %1…").arg(info.fileName())}};
    emit isoFilesChanged();
    const qint64 size = info.size();
    // Its SHA-256, read in the background (a few GB): the window stays responsive.
    m_isoThread = QThread::create([this, file, size] {
        QFile f(file);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QString error;
        if (!f.open(QIODevice::ReadOnly)) {
            error = QStringLiteral("read");
        } else {
            qint64 done = 0;
            int lastStep = -1;
            while (!f.atEnd()) {
                if (m_isoCancel) {
                    error = QStringLiteral("cancelled");
                    break;
                }
                const QByteArray chunk = f.read(4 << 20);
                if (chunk.isEmpty()) {
                    error = QStringLiteral("read");
                    break;
                }
                hash.addData(chunk);
                done += chunk.size();
                const int step = size > 0 ? int(done * 100 / size) : 0;
                if (step != lastStep) {
                    lastStep = step;
                    QMetaObject::invokeMethod(this, [this, step] {
                        m_isoCheck.insert(QStringLiteral("progress"), step / 100.0);
                        emit isoFilesChanged();
                    }, Qt::QueuedConnection);
                }
            }
        }
        const QString sha = error.isEmpty() ? QString::fromLatin1(hash.result().toHex()) : QString();
        QMetaObject::invokeMethod(this, [this, file, sha, size, error] { finishIsoCheck(file, sha, size, error); },
                                  Qt::QueuedConnection);
    });
    connect(m_isoThread, &QThread::finished, m_isoThread, &QObject::deleteLater);
    m_isoThread->start();
}

void HubEngine::cancelIsoCheck()
{
    m_isoCancel = true;
}

void HubEngine::finishIsoCheck(const QString &file, const QString &sha, qint64 size, const QString &error)
{
    m_isoThread = nullptr;
    m_isoCheck = idleCheck();
    if (error == QLatin1String("read")) {
        m_isoCheck = {{"state", QStringLiteral("error")}, {"progress", 0.0}, {"message", tr("This file can't be read.")}};
    } else if (error.isEmpty()) {
        const QVariantMap release = releaseOfIso(sha);
        const qint64 listed = qint64(release.value("size").toDouble());
        if (release.isEmpty() || (listed > 0 && listed != size)) {
            m_isoCheck = {{"state", QStringLiteral("error")}, {"progress", 0.0},
                          {"message", tr("This file isn't an ISO the release server lists, so Asima Hub doesn't write it. It may be incomplete or changed: download it again, here or from the website.")}};
        } else {
            m_chosenIso = QVariantMap{{"file", file}, {"name", release.value("name")},
                                      {"detail", release.value("test").toBool() ? tr("Your file, matched to the signed list · a test version")
                                                                                : tr("Your file, matched to the signed list")},
                                      {"sha256", sha}, {"size", double(size)}, {"edition", release.value("edition")},
                                      {"version", release.value("version")}};
            emit toast(tr("%1 is ready to be written to a USB stick.").arg(release.value("name").toString()), QStringLiteral("ok"));
        }
    }
    refreshIsoFiles();
}

// ───────────────────────────────────────────────────────────────────────── demo

QString HubEngine::pcSummary() const
{
    return PcCheck::summary(m_pcCheck);
}

void HubEngine::loadDemo()
{
    m_pcCheck = PcCheck::demo();
    m_product = kMain;
    m_installed = QStringLiteral("2026.12.02.1");
    m_edition = kMain;
    const QJsonObject feed = QJsonDocument::fromJson(R"({
      "format": 2,
      "releases": [
        { "version": "2026.12.02.1", "productId": "asimaos", "channel": "stable", "date": "2026-12-02",
          "notes": ["The first stable release", "HP, Canon and Epson printers, and scanners",
                    "The start menu shows each version's number"],
          "update": { "url": "https://example.invalid/asimaos-2026.12.02.1-x86_64.aosupd", "size": 3628642376,
                      "sha256": "0000000000000000000000000000000000000000000000000000000000000000" },
          "iso": { "url": "https://example.invalid/asimaos-2026.12.02.1-x86_64.iso", "size": 4787363840,
                   "sha256": "1111111111111111111111111111111111111111111111111111111111111111" } },
        { "version": "2026.12.10.1", "productId": "asimaos-lts", "channel": "beta", "date": "2026-12-12",
          "notes": ["The first Arch build of Asima OS Cosmic",
                    "Validated in virtual machines; this sample is not a public release"],
          "update": { "url": "https://example.invalid/asimaos-lts-2026.12.10.1-x86_64.aosupd", "size": 3289645056,
                      "sha256": "2222222222222222222222222222222222222222222222222222222222222222" },
          "iso": { "url": "https://example.invalid/asimaos-lts-2026.12.10.1-x86_64.iso", "size": 4294967296,
                   "sha256": "3333333333333333333333333333333333333333333333333333333333333333" } }
      ],
      "news": [
        { "date": "2026-12-13", "title": "The December test round is complete",
          "text": "Both editions passed the virtual-machine round; release rebuilds still need asimaos-official approval.",
          "link": "https://example.invalid/news" },
        { "date": "2026-12-02", "title": "Stable 1.12: the first stable release",
          "text": "Asima OS is ready for everyday use. Thank you to everyone who tested the betas." }
      ]
    })").object();
    // The LTS sample is a beta because no LTS release has been published. Demo mode shows test
    // versions so the other edition can still be demonstrated without calling it stable.
    m_testVersions = true;
    applyFeed(feed);
}

void HubEngine::setDemoState(const QString &state)
{
    const double total = m_latest.value("size").toDouble();
    if (state == QLatin1String("downloading")) {
        setDownload(QStringLiteral("update"), {{"active", true}, {"received", total * 0.42}, {"total", total}, {"done", false}});
    } else if (state == QLatin1String("downloaded")) {
        setDownload(QStringLiteral("update"), {{"active", false}, {"received", total}, {"total", total}, {"done", true},
                     {"file", QStringLiteral("~/Downloads/%1-%2-x86_64.aosupd").arg(m_edition, m_latest.value("version").toString())}});
    } else if (state == QLatin1String("iso-downloading") || state == QLatin1String("iso-downloaded")) {
        const double iso = m_latest.value("iso").toMap().value("size").toDouble();
        const bool done = state == QLatin1String("iso-downloaded");
        setDownload(QStringLiteral("iso"), {{"active", !done}, {"received", done ? iso : iso * 0.61}, {"total", iso}, {"done", done},
                                            {"file", done ? QStringLiteral("~/Downloads/%1-%2-x86_64.iso").arg(m_edition, m_latest.value("version").toString())
                                                          : QString()}});
        refreshIsoFiles();
    } else if (state == QLatin1String("iso-chosen")) {
        // An ISO from the website, matched to the signed list.
        setDemoState(QStringLiteral("iso-downloaded"));
        m_chosenIso = QVariantMap{{"file", QStringLiteral("~/Downloads/asimaos-lts-2026.12.10.1-x86_64.iso")},
                                  {"name", QStringLiteral("Asima OS Cosmic Beta 1.12 (2026.12.10.1)")},
                                  {"detail", tr("Your file, matched to the signed list")},
                                  {"sha256", QStringLiteral("3333333333333333333333333333333333333333333333333333333333333333")},
                                  {"size", 4294967296.0}, {"edition", kLts}, {"version", QStringLiteral("2026.12.10.1")}};
        refreshIsoFiles();
    } else if (state == QLatin1String("lts")) {
        setEdition(kLts);
    } else if (state == QLatin1String("writing") || state == QLatin1String("written")) {
        setDemoState(QStringLiteral("iso-downloaded"));   // a stick is written only from a checked ISO
    } else if (state == QLatin1String("empty")) {
        // A feed with news but no published version yet.
        m_latest.clear();
        m_releases.clear();
        emit feedChanged();
    } else if (state == QLatin1String("unset")) {
        m_feedUrl = QUrl();
        m_feedState = QStringLiteral("unset");
        m_latest.clear();
        m_releases.clear();
        m_news.clear();
        emit feedChanged();
    }
}

void HubEngine::onNotificationAction(uint, const QString &action)
{
    if (action == QLatin1String("open") || action == QLatin1String("default"))
        QProcess::startDetached(QCoreApplication::applicationFilePath(), {});
    QCoreApplication::quit();
}
