#pragma once

#include <QQmlEngine>
#include <QtQml/qqmlregistration.h>

#include <QCryptographicHash>
#include <QFile>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>

class QNetworkAccessManager;
class QNetworkReply;
class QThread;

// Data and actions behind Asima Hub, the online app: it is never part of the Asima OS system
// image. Everything online lives here, so the system apps never go on the internet (asimaos
// docs/decisions.md, D2, D27 and D39).
//
// The Hub is the same on every computer (D75): it downloads the ISO of either edition (Asima OS or
// Asima OS Cosmic), writes the USB stick to install it with, and downloads update files, which
// Asima Updater installs on the computer itself or, carried on a USB stick, on another one. Running
// on Asima OS changes only which page opens first (Updates) and which edition is shown first (its
// own). It only tells and fetches: it changes nothing on the computer but the stick it is asked to
// write.
//
// It reads one JSON feed and its detached signature, feed.json.sig, made with the feed key
// (feedcheck.h). Where from (Stable 1.12): the address this version ships (ASIMAOS_HUB_FEED at
// build time, or the ASIMAOS_HUB_FEED environment variable), then the sources the person added,
// tried in turn; the shipped one changes only with an update of the Hub. A feed whose signature
// doesn't verify is refused as a whole, whichever source sent it:
//
//   { "format": 2,
//     "releases": [ { "version": "2027.01.02", "productId": "asimaos", "channel": "stable", "date": "2026-12-27", "name": "2027.01.02", "notes": ["…"],
//                     "update": { "url": "https://…/asimaos-2026.12.02.1-x86_64.aosupd", "size": …, "sha256": "…",
//                                 "mirrors": ["https://…"] },
//                     "iso":    { "url": "https://…/asimaos-2026.12.02.1-x86_64.iso", "size": …, "sha256": "…" } } ],
//     "news":   [ { "date": "2026-12-02", "title": "…", "text": "…", "link": "https://…" } ] }
// (productId: asimaos or asimaos-lts; a release without one is Asima OS's, as in feeds made before
// the editions were split. A feed may hold more, such as the app groups and looks of Hub versions
// before D69: ignored.)
//
// Stable versions are offered; test versions (beta) only when the person switches them on.
// Downloads land in the Downloads folder and are kept only when their SHA-256 matches the signed
// feed; Asima Updater checks the release signature again before installing anything. When the
// file's address fails, its mirrors in the feed are tried, then the person's download sources with
// the same file name. An ISO from elsewhere (the website, a mirror) can be written too, once its
// SHA-256 matches an ISO in the signed feed. Demo mode: a sample feed (design work, screenshots).
class HubEngine : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Backend)
    QML_SINGLETON
    Q_PROPERTY(QString installed READ installed CONSTANT)            // the running Asima OS version
    Q_PROPERTY(QString product READ product CONSTANT)              // asimaos | asimaos-lts, empty outside Asima OS
    // The edition shown: asimaos | asimaos-lts (at first the running one, else Asima OS), and
    // both: [{ id, name, summary, version, running }] (version: its newest in the feed, or empty).
    Q_PROPERTY(QString edition READ edition WRITE setEdition NOTIFY feedChanged)
    Q_PROPERTY(QVariantList editions READ editions NOTIFY feedChanged)
    // The edition shown is the one this computer runs: its updates install here.
    Q_PROPERTY(bool installedHere READ installedHere NOTIFY feedChanged)
    Q_PROPERTY(bool configured READ configured CONSTANT)             // a feed address is set
    Q_PROPERTY(QString feedState READ feedState NOTIFY feedChanged)  // loading | ok | error | unset
    Q_PROPERTY(QString feedError READ feedError NOTIFY feedChanged)
    // The edition's newest release: { version, name, channel, date, size, notes, newer, url,
    // sha256, iso } (empty without a feed); iso: { url, size, sha256 } or empty.
    Q_PROPERTY(QVariantMap latest READ latest NOTIFY feedChanged)
    // The edition's releases in the feed, newest first: { version, name, date, notes, current, test }.
    Q_PROPERTY(QVariantList releases READ releases NOTIFY feedChanged)
    // News, newest first: { date, title, text, link }.
    Q_PROPERTY(QVariantList news READ news NOTIFY feedChanged)
    // The update file's and the ISO's download: { active, received, total, done, file, error }
    Q_PROPERTY(QVariantMap download READ download NOTIFY downloadChanged)
    Q_PROPERTY(QVariantMap isoDownload READ isoDownload NOTIFY downloadChanged)
    // Asima Hub's own newest version from the signed feed (D89): { version, newer, state:
    // "" | downloading | ready | done, received, total, error, file, url, size, sha256, mirrors }
    Q_PROPERTY(QVariantMap hubUpdate READ hubUpdate NOTIFY hubUpdateChanged)
    // The ISOs ready for a USB stick: the checked downloads of either edition, and an ISO the person
    // chose that matches the signed feed: [{ file, name, detail, sha256, size, edition, version }].
    Q_PROPERTY(QVariantList isoFiles READ isoFiles NOTIFY isoFilesChanged)
    // The check of a chosen ISO: { state: "" | checking | error, progress 0–1, message }.
    Q_PROPERTY(QVariantMap isoCheck READ isoCheck NOTIFY isoFilesChanged)
    // "What you'll get on this PC" (pccheck.h): items, and one line about them.
    Q_PROPERTY(QVariantList pcCheck READ pcCheck CONSTANT)
    Q_PROPERTY(QString pcSummary READ pcSummary CONSTANT)
    // Where the Hub goes online (Stable 1.12): the feed's sources [{ url, builtin, enabled }]
    // (the built-in one fixed, the person's own can be switched off or removed), tried in turn,
    // and the person's download mirrors [{ url }]. Signed data stays safe from any of them.
    Q_PROPERTY(QVariantList feedSources READ feedSources NOTIFY sourcesChanged)
    // Test versions (the beta channel) offered too, the person's choice; off: stable versions only.
    Q_PROPERTY(bool testVersions READ testVersions WRITE setTestVersions NOTIFY feedChanged)
    Q_PROPERTY(QVariantList downloadSources READ downloadSources NOTIFY sourcesChanged)

public:
    // The one instance main() makes; QML gets it as the Backend singleton (known at build time,
    // so qmllint and the QML compiler see its properties).
    static inline HubEngine *instance = nullptr;
    static HubEngine *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(instance, QJSEngine::CppOwnership);
        return instance;
    }

    explicit HubEngine(bool demo, QObject *parent = nullptr);
    ~HubEngine() override;

    QString installed() const { return m_installed; }
    QString product() const { return m_product; }
    QString edition() const { return m_edition; }
    void setEdition(const QString &edition);
    QVariantList editions() const;
    bool installedHere() const { return !m_product.isEmpty() && m_product == m_edition; }
    bool configured() const { return !enabledFeeds().isEmpty(); }
    QString feedState() const { return m_feedState; }
    QString feedError() const { return m_feedError; }
    QVariantMap latest() const { return m_latest; }
    QVariantList releases() const { return m_releases; }
    QVariantList news() const { return m_news; }
    QVariantMap download() const { return m_download; }
    QVariantMap isoDownload() const { return m_isoDownload; }
    QVariantMap hubUpdate() const { return m_hubUpdate; }
    QVariantList isoFiles() const { return m_isoFiles; }
    QVariantMap isoCheck() const { return m_isoCheck; }
    QVariantList pcCheck() const { return m_pcCheck; }
    QString pcSummary() const;

    // An edition's name as people see it: "Asima OS", "Asima OS Cosmic".
    static QString editionName(const QString &edition);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void downloadLatest();                // the update file
    Q_INVOKABLE void downloadIso();                   // the ISO, for a USB stick
    Q_INVOKABLE void cancelDownload();
    // The downloaded update goes to Asima Updater (Stable 1.12): the file opens through the
    // desktop portal in the app that handles .aosupd files, which checks it and installs it.
    Q_INVOKABLE void openInUpdater();
    // The folder with a finished download ("update" or "iso"), in the file manager.
    Q_INVOKABLE void showDownload(const QString &kind);   // "update", "iso" or "hub"
    // Asima Hub updates itself (D89): the AppImage downloads beside itself, is checked against the
    // signed feed's SHA-256 and replaces the running file, then starts again; on Windows the
    // downloaded installer is started; a development build downloads it to Downloads.
    Q_INVOKABLE void updateHub();
    // An ISO the person already has: its SHA-256 is worked out (in the background) and looked for
    // in the signed feed; only a match is offered for a USB stick.
    Q_INVOKABLE void chooseIso(const QUrl &file);
    Q_INVOKABLE void cancelIsoCheck();
    Q_INVOKABLE void openLink(const QString &url);
    QVariantList feedSources() const;
    QVariantList downloadSources() const;
    bool testVersions() const { return m_testVersions; }
    // remember: kept in the Hub's settings (false for --check-feed).
    void setTestVersions(bool on, bool remember = true);
    // The person's own sources (https only): added, switched off, removed. The built-in feed
    // address changes only with an update of the Hub.
    Q_INVOKABLE void addFeedSource(const QString &url);
    Q_INVOKABLE void removeFeedSource(const QString &url);
    Q_INVOKABLE void setFeedSourceEnabled(const QString &url, bool on);
    Q_INVOKABLE void addDownloadSource(const QString &url);
    Q_INVOKABLE void removeDownloadSource(const QString &url);

    // Checks a feed against its signature with `key` and, when it verifies, takes it as the
    // current feed. The release server's feed and --check-feed (tests) both come through here.
    bool loadFeed(const QByteArray &data, const QByteArray &signature, const QByteArray &key, QString *error = nullptr);
    // The ISO in the signed feed with this SHA-256, of any edition and channel: { edition, version,
    // name, test, size }, or empty.
    QVariantMap releaseOfIso(const QString &sha256) const;

    // Puts the demo into a state for screenshots: downloading, downloaded, iso-downloading,
    // iso-downloaded, iso-chosen, lts, empty, unset.
    void setDemoState(const QString &state);

    // "2026.12.01.1" > "2026.11.18.1"
    static int compareVersions(const QString &a, const QString &b);

public slots:
    // --check: the new-version notification's button (org.freedesktop.Notifications ActionInvoked).
    void onNotificationAction(uint id, const QString &action);

signals:
    void feedChanged();
    void downloadChanged();
    void hubUpdateChanged();
    void isoFilesChanged();
    void sourcesChanged();
    void toast(const QString &message, const QString &tone);

private:
    void applyFeed(const QJsonObject &feed);
    void failFeed(const QString &message);
    void loadDemo();
    void startDownload(const QString &kind);          // "update" or "iso"
    void fetchDownload(const QString &kind, const QUrl &url);
    void fetchHubUpdate(const QUrl &url);
    QStringList enabledFeeds() const;
    void tryFeed(int index, const QString &lastError);
    QVariantMap &stateOf(const QString &kind);
    void setDownload(const QString &kind, const QVariantMap &changes);
    QString targetPath(const QString &kind, const QString &edition, const QString &version) const;
    // The edition's newest release in the feed that the person is offered (stable, or any channel
    // with test versions on), or empty.
    QJsonObject newestOf(const QString &edition) const;
    void refreshIsoFiles();
    void finishIsoCheck(const QString &file, const QString &sha, qint64 size, const QString &error);

    bool m_demo;
    bool m_testVersions = false;
    QJsonObject m_feed;                 // the feed shown, read again when the edition or channel choice changes
    QString m_installed, m_product, m_edition, m_feedState, m_feedError, m_activeKind, m_activeTarget;
    QString m_builtinFeed;
    QUrl m_feedUrl;                     // the source the shown feed came from
    QStringList m_downloadTries;        // mirrors left for the download in progress
    QVariantMap m_latest, m_download, m_isoDownload, m_isoCheck, m_chosenIso, m_hubUpdate;
    QVariantList m_releases, m_news, m_pcCheck, m_isoFiles;
    QNetworkAccessManager *m_net = nullptr;
    QPointer<QNetworkReply> m_reply;
    QFile m_part;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    QString m_expectedSha;
    qint64 m_expectedSize = 0;
    QPointer<QNetworkReply> m_hubReply;
    QFile m_hubPart;
    QCryptographicHash m_hubHash{QCryptographicHash::Sha256};
    QString m_hubExpectedSha, m_hubTarget;
    qint64 m_hubExpectedSize = 0;
    QStringList m_hubTries;
    QThread *m_isoThread = nullptr;     // works out a chosen ISO's SHA-256
    std::atomic_bool m_isoCancel{false};
};
