# Asima Hub

Asima OS's online companion, the same on every computer (D75): it downloads Asima OS (either
edition), writes the USB stick to install it with, and downloads update files, which Asima Updater
installs, on the computer itself or, carried on a USB stick, on another one. It also shows the
project's news. It is never part of the Asima OS image, and it changes nothing on the computer but
the USB stick it is asked to write: install it only if you want it.

App ID `io.github.asimaos.Hub`. Qt 6 and QML, with Asima UI, the design system it shares with the
Asima OS apps. It ships as an AppImage for Linux and as a Windows installer and portable zip
(D89); it updates itself from the signed release feed. Website: [asimaos.pages.dev](https://asimaos.pages.dev/) · the OS:
[asimaos/asimaos-kde](https://github.com/asimaos/asimaos-kde) · community:
[Discord](https://discord.gg/CC78snXd7w).

## What it does

| Page | Shows | Actions |
| --- | --- | --- |
| Download | The two editions, Asima OS (KDE Plasma, the newest kernel) and Asima OS Cosmic (COSMIC, the same kernel and base as Main), each with its newest version; "What you'll get on this PC"; the chosen edition's ISO | Download the ISO (resumes where it stopped, tries the file's mirrors), checked against the feed's SHA-256; then "Write it to a USB stick" |
| USB stick | The ISOs ready to write: the ones downloaded here, and one the person chose from the computer once its SHA-256 matches an ISO in the signed feed; the USB sticks plugged in | Write the ISO to a stick (below), and how to start a computer from it |
| Updates | The chosen edition's newest release (test versions too when switched on); on Asima OS its own edition first, with the version installed now | Download the update file, checked against the feed's SHA-256. On a computer running that edition: "Open in Asima Updater" (the file opens through the desktop portal in Asima Updater, which checks its signature and edition and installs it). Elsewhere: "Show the file", with the steps to carry it to the other computer on a USB stick |
| What's new | The news, and the notes of every version of the chosen edition, the installed one marked | Read more (a news item's link) |
| Sources | Where the Hub goes online | Add, switch off or remove feed sources and download sources of your own |

Only the first page differs: on Asima OS the Hub opens on Updates (with its own edition), elsewhere
on Download (with Asima OS). Every feature is there on both.

| Runs on | As | Updates itself | Status |
| --- | --- | --- | --- |
| Linux | AppImage (Linux from 2022 on: glibc 2.35 or newer), with Qt, OpenSSL and the Breeze icons inside | Yes: the newer AppImage is downloaded from the signed feed, checked against its SHA-256 and replaces the running file, then restarts | Built: on GitHub Releases (SourceForge mirror pending) |
| Windows 10 and 11 | Installer (`AsimaHub-Setup-x86_64.exe`) and portable zip (`AsimaHub-windows-x86_64.zip`), cross-compiled with Fedora's MinGW Qt 6 (`packaging/windows.sh`) | Yes: the newer installer is downloaded from the signed feed, checked against its SHA-256 and started | Built; not yet tried on Windows; not code-signed yet (SmartScreen warns) |

The Hub's own files are attached to this repository's GitHub Releases; `releases/latest/download/<file>`
always gives the newest. On Asima OS, "Get Asima Hub" in Asima Setup downloads it through its
built-in App Center engine from there (Asima Setup and Asima App Center are the system apps whose
online addresses can change).

**Current source version:** `2027.01.02` (the same public number as Asima OS, D81; synced to the
OS in the next release). The last published build is `1.12.2` on GitHub Releases with the AppImage,
Windows installer and Windows portable archive, and the older Flatpak bundle; the SourceForge
mirror is pending while SourceForge's File Release System is unavailable. New releases carry the
AppImage, the Windows installer and the Windows portable zip only (D89).

**"What you'll get on this PC" never refuses anyone.** It reads `/sys` and `/proc` as the
installer does and, like the installer, switches features off and says why: no TPM 2.0 means the
disk asks for its passphrase at each start; Secure Boot off means no lockdown of unsigned drivers;
an NVIDIA card older than GTX 16xx / RTX 20xx runs the desktop well and games less well. Only three
things stop an install, because the PC can't start or hold Asima OS: a processor that isn't 64-bit
x86, a start in legacy BIOS mode (the check says how to switch to UEFI) and no disk of at least
48 GB. What can't be read (the firmware, from inside a sandbox or a container) is said, never
guessed; the installer on the stick checks it again, chooses the disk and erases only that one.
`asimaos-hub --pc-check` prints the check (`ASIMAOS_HUB_TEST_SYSROOT` puts a folder in front of
`/sys` and `/proc`, for the tests).

**Writing the USB stick** goes through UDisks, like the desktop's own disk tools. Only whole USB or
removable drives are offered (never one UDisks counts as part of the system, never a read-only
one); one smaller than the ISO is marked "Too small". After a typed `ERASE`, the Hub checks that
the stick is still the one listed (the same drive and size, so another disk plugged in under its
name is never written), unmounts its partitions and has UDisks open it exclusively, which asks for
the administrator's password. It writes the ISO, flushes it, compares what it wrote with the feed's
SHA-256, then reads the stick back and compares again; only then does it call the stick ready.
`asimaos-hub --write-test ISO --sha256 HEX` writes to the file named by `ASIMAOS_HUB_TEST_TARGET`
instead (the tests; without it nothing is written).

**An ISO from elsewhere** (the website, SourceForge, a mirror) is written only when it is one the
signed feed lists: the Hub works out its SHA-256 in the background (with a Stop button) and looks
for it among every ISO in the feed, of both editions and every channel. A match is offered under its
edition and release name ("Asima OS Cosmic 2027.01.02"); anything else is refused with the
reason.

**Sources.** Services move over the years, so the Sources page lists where the Hub goes online: the
feed address this version ships (only an update of the Hub changes it), then sources the person
adds, tried in turn; and for the downloads, after the file's own address and its mirrors in the
feed, download sources of the person's (the same file name in another folder). Signed data stays
safe from any source: the feed is checked against the feed key, the downloads against the feed's
SHA-256.

**The feed** (format 2, built) is one JSON file on the Asima OS website,
`https://asimaos.pages.dev/feed/feed.json`, with a detached Ed25519 signature,
`feed.json.sig`, made with the **feed key**. The Hub carries the feed key's public half
(`src/feedcheck.h`, with its fingerprint) and refuses a feed whose signature doesn't verify, as a
whole; the release key stays for the OS. The website's `scripts/make-feed` builds the feed from the
website's news posts and its `feed/` folder (the published versions of both editions with their
channel and mirrors) and signs it. The update file and the ISO are checked against
the feed's SHA-256, and Asima Updater checks an update's release signature again.

```json
{ "format": 2,
  "releases": [ { "version": "2027.01.02", "productId": "asimaos", "channel": "stable", "date": "2026-12-27", "name": "2027.01.02", "notes": ["…"],
                  "update": { "url": "https://downloads.sourceforge.net/project/asima-os/main/stable/latest/asimaos-x86_64.aosupd", "size": 3463950408, "sha256": "…",
                              "mirrors": ["https://archive.org/download/asimaos-main-stable/asimaos-x86_64.aosupd"] },
                  "iso":    { "url": "https://downloads.sourceforge.net/project/asima-os/main/stable/latest/asimaos-x86_64.iso", "size": 4621869056, "sha256": "…",
                              "mirrors": ["https://archive.org/download/asimaos-main-stable/asimaos-x86_64.iso"] } } ],
  "news":   [ { "date": "2026-12-20", "title": "…", "text": "…", "link": "https://…" } ] }
```

`productId` is the edition: `asimaos` or `asimaos-cosmic` (the earlier `asimaos-lts` stays accepted
as an alias; a release without one is Asima OS's, as in feeds made before the editions were split).
The feed also carries Asima Hub's own newest version under `hub`:
`{ "version": "2027.01.09", "channel": "stable", "linux": { url, size, sha256, mirrors }, "windows": { … } }`
(D89). Older Hub versions read `groups`, `look`, `links` and `reports` too; this one ignores them.

The feed's address is set at build time (`ASIMAOS_HUB_FEED`, https only); builds without one say
so. `asimaos-hub --check-feed FILE [--feed-key HEX] [--test-versions] [--edition asimaos-cosmic] [--iso-sha256 HEX]`
checks a feed file against `FILE.sig` and prints what the Hub reads from it for that edition, and
which release an ISO with that SHA-256 is (the tests use it). It reads the installed Asima OS
version from `/etc/os-release` and saves downloads in the Downloads folder, from where Asima Updater
opens them; on the system bus it talks only to UDisks, to write the ISO to a USB stick, and on the
session bus only to the notification service. The AppImage and Windows builds are made by
`packaging/appimage.sh` and `packaging/windows.sh`; see [DEVELOPING.md](DEVELOPING.md).

## Downloads

The Hub's own files are attached to this repository's GitHub Releases and its SourceForge product
folder (`applications/asimaoshub/`). A release contains:

- `AsimaHub-x86_64.AppImage` — the AppImage for Linux.
- `AsimaHub-Setup-x86_64.exe` — the Windows installer.
- `AsimaHub-windows-x86_64.zip` — the portable Windows build.
- `SHA256SUMS` — the SHA-256 checksums of the files in the release folder.

Check a downloaded file against `SHA256SUMS` when it is provided. Asima Hub is free and open source
and does not ask for donations.

## Building and developing

Build, test, release and packaging instructions are in [DEVELOPING.md](DEVELOPING.md).

## Credits

What Asima Hub is built on, and the help it had: [CREDITS.md](CREDITS.md).

## License

GPL-3.0-or-later, like Asima OS.
