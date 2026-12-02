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

#include <functional>

class QDBusMessage;
class QNetworkAccessManager;
class QNetworkReply;

// Data and actions behind Asima Hub, the online app: it is never part of the Asima OS system
// image. Everything online lives here, so the system apps never go on the internet (asimaos
// docs/decisions.md, D2, D27 and D39).
//
// It reads one JSON feed and its detached signature, feed.json.sig, made with the feed key
// (feedcheck.h). Where from (Stable 1.12): the address this version ships (ASIMAOS_HUB_FEED at
// build time, or the ASIMAOS_HUB_FEED environment variable), then the sources the person added,
// tried in turn; the shipped one changes only with an update of the Hub. A feed whose signature
// doesn't verify is refused as a whole, whichever source sent it:
//
//   { "format": 2,
//     "releases": [ { "version": "2026.12.02.1", "channel": "stable", "date": "2026-12-02", "notes": ["…"],
//                     "update": { "url": "https://…/asimaos-2026.12.02.1-x86_64.aosupd", "size": …, "sha256": "…",
//                                 "mirrors": ["https://…"] },
//                     "iso":    { "url": "https://…/asimaos-2026.12.02.1-x86_64.iso", "size": …, "sha256": "…" } } ],
//     "news":   [ { "date": "2026-12-02", "title": "…", "text": "…", "link": "https://…" } ],
//     "groups": [ { "id": "gaming", "title": "Gaming", "summary": "…", "apps": [ { "kind": "flatpak", "id": "…", "name": "…" } ] } ],
//     "look":   { "id": "…", "title": "…", "summary": "…", "files": […], "parts": […], "settings": […] },
//     "links":  { "guides": "https://…", "wiki": "https://…", "website": "https://…" },
//     "reports": { "email": "…" } }
//
// Stable versions are offered; test versions (beta) only when the person switches them on.
// Downloads land in the Downloads folder, are checked against the feed's SHA-256 and handed to
// Asima Updater, which checks the release signature again before installing anything. When the
// file's address fails, its mirrors in the feed are tried, then the person's download sources with
// the same file name. On Asima OS the app groups' ticked apps and the look ("Reinvent Asima OS
// UI") go to Asima App Center's session service, the Hub's only opening for changes; elsewhere
// the apps open in the computer's software store. Demo mode: a sample feed (design work,
// screenshots).
class HubEngine : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Backend)
    QML_SINGLETON
    Q_PROPERTY(QString installed READ installed CONSTANT)            // the running Asima OS version
    Q_PROPERTY(bool configured READ configured CONSTANT)             // a feed address is set
    Q_PROPERTY(QString feedState READ feedState NOTIFY feedChanged)  // loading | ok | error | unset
    Q_PROPERTY(QString feedError READ feedError NOTIFY feedChanged)
    // The newest release: { version, channel, date, size, notes, newer, url, sha256, iso } (empty
    // without a feed); iso: { url, size, sha256 } or empty.
    Q_PROPERTY(QVariantMap latest READ latest NOTIFY feedChanged)
    // Every release in the feed, newest first: { version, date, notes, current }.
    Q_PROPERTY(QVariantList releases READ releases NOTIFY feedChanged)
    // News, newest first: { date, title, text, link }.
    Q_PROPERTY(QVariantList news READ news NOTIFY feedChanged)
    // Guides, wiki, website: { id, title, detail, icon, url }.
    Q_PROPERTY(QVariantList links READ links NOTIFY feedChanged)
    // The update file's and the ISO's download: { active, received, total, done, file, error }
    Q_PROPERTY(QVariantMap download READ download NOTIFY downloadChanged)
    Q_PROPERTY(QVariantMap isoDownload READ isoDownload NOTIFY downloadChanged)
    // "What you'll get on this PC" (pccheck.h): items, and one line about them.
    Q_PROPERTY(QVariantList pcCheck READ pcCheck CONSTANT)
    Q_PROPERTY(QString pcSummary READ pcSummary CONSTANT)
    Q_PROPERTY(bool canSendReports READ canSendReports NOTIFY feedChanged)
    // { text, state ("" | mail | error), message }
    Q_PROPERTY(QVariantMap report READ report NOTIFY reportChanged)
    // The feed's app groups (D39): [{ id, title, summary, apps: [{ kind, id, name }] }].
    Q_PROPERTY(QVariantList groups READ groups NOTIFY feedChanged)
    // Where the Hub goes online (Stable 1.12): the feed's sources [{ url, builtin, enabled }]
    // (the built-in one fixed, the person's own can be switched off or removed), tried in turn,
    // and the person's download mirrors [{ url }]. Signed data stays safe from any of them.
    Q_PROPERTY(QVariantList feedSources READ feedSources NOTIFY sourcesChanged)
    // Test versions (the beta channel) offered too, the person's choice; off: stable versions only.
    Q_PROPERTY(bool testVersions READ testVersions WRITE setTestVersions NOTIFY feedChanged)
    // "Reinvent Asima OS UI": the look the feed offers { id, title, summary, parts: [{ kind, name }] }
    // (empty when none), and the one Asima App Center says is applied { id, title }.
    Q_PROPERTY(QVariantMap look READ look NOTIFY feedChanged)
    Q_PROPERTY(QVariantMap appliedLook READ appliedLook NOTIFY appliedLookChanged)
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

    QString installed() const { return m_installed; }
    bool configured() const { return !enabledFeeds().isEmpty(); }
    QString feedState() const { return m_feedState; }
    QString feedError() const { return m_feedError; }
    QVariantMap latest() const { return m_latest; }
    QVariantList releases() const { return m_releases; }
    QVariantList news() const { return m_news; }
    QVariantList links() const { return m_links; }
    QVariantMap download() const { return m_download; }
    QVariantMap isoDownload() const { return m_isoDownload; }
    QVariantList pcCheck() const { return m_pcCheck; }
    QString pcSummary() const;
    bool canSendReports() const { return !m_reportEmail.isEmpty(); }
    QVariantMap report() const { return m_report; }
    QVariantList groups() const { return m_groups; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void downloadLatest();                // the update file
    Q_INVOKABLE void downloadIso();                   // the ISO, for a USB stick
    Q_INVOKABLE void cancelDownload();
    // The downloaded update goes to Asima Updater (Stable 1.12): the file opens through the
    // desktop portal in the app that handles .aosupd files, which checks it and installs it.
    Q_INVOKABLE void openInUpdater();
    Q_INVOKABLE void openLink(const QString &url);
    Q_INVOKABLE void loadReport(const QUrl &file);    // a report saved by Asima Maintenance
    Q_INVOKABLE void setReportText(const QString &text);
    Q_INVOKABLE void sendReport();                    // saves it and opens the mail app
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
    // An app of a group, in the computer's software store (appstream://), else its Flathub page.
    Q_INVOKABLE void openApp(const QString &id);
    // On Asima OS, through Asima App Center's session service (the Hub's only opening for changes;
    // App Center asks the person first): the ticked apps [{ kind, id, name }], the feed's look,
    // and its undo. refreshLook asks App Center which look is applied.
    Q_INVOKABLE void installApps(const QVariantList &apps);
    Q_INVOKABLE void applyLook();
    Q_INVOKABLE void undoLook();
    Q_INVOKABLE void refreshLook();
    QVariantMap look() const { return m_look; }
    QVariantMap appliedLook() const { return m_appliedLook; }

    // Checks a feed against its signature with `key` and, when it verifies, takes it as the
    // current feed. The release server's feed and --check-feed (tests) both come through here.
    bool loadFeed(const QByteArray &data, const QByteArray &signature, const QByteArray &key, QString *error = nullptr);

    // Puts the demo into a state for screenshots: downloading, downloaded, iso-downloading,
    // iso-downloaded, empty, report, unset.
    void setDemoState(const QString &state);

    // "2026.12.01.1" > "2026.11.18.1"
    static int compareVersions(const QString &a, const QString &b);

public slots:
    // --check: the new-version notification's button (org.freedesktop.Notifications ActionInvoked).
    void onNotificationAction(uint id, const QString &action);

signals:
    void feedChanged();
    void downloadChanged();
    void reportChanged();
    void sourcesChanged();
    void appliedLookChanged();
    void toast(const QString &message, const QString &tone);

private:
    void applyFeed(const QJsonObject &feed);
    void failFeed(const QString &message);
    void loadDemo();
    void startDownload(const QString &kind);          // "update" or "iso"
    void fetchDownload(const QString &kind, const QUrl &url);
    QStringList enabledFeeds() const;
    void tryFeed(int index, const QString &lastError);
    // A call to App Center; tried again a few times while it starts (D-Bus activation).
    void callAppCenter(const QString &method, const QVariantList &args, std::function<void(const QDBusMessage &)> done,
                       int tries = 4);
    QVariantMap &stateOf(const QString &kind);
    void setDownload(const QString &kind, const QVariantMap &changes);
    QString targetPath(const QString &kind, const QString &version) const;

    bool m_demo;
    bool m_testVersions = false;
    QJsonObject m_feed;                 // the feed shown, read again when the channel choice changes
    QString m_installed, m_feedState, m_feedError, m_reportEmail, m_activeKind;
    QString m_builtinFeed;
    QUrl m_feedUrl;                     // the source the shown feed came from
    QStringList m_downloadTries;        // mirrors left for the download in progress
    QVariantMap m_latest, m_download, m_isoDownload, m_report, m_look, m_appliedLook;
    QString m_lookJson;                 // the feed's look, as App Center gets it
    QVariantList m_releases, m_news, m_links, m_groups, m_pcCheck;
    QNetworkAccessManager *m_net = nullptr;
    QPointer<QNetworkReply> m_reply;
    QFile m_part;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    QString m_expectedSha;
    qint64 m_expectedSize = 0;
};
